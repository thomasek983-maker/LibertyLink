(() => {
  const $=selector=>document.querySelector(selector);const csrfSafeOrigin=window.LIBERTYLINK_COMMUNITY_API_ORIGIN;
  let origin=null;try{if(csrfSafeOrigin){const u=new URL(csrfSafeOrigin);if(u.protocol==='https:'&&u.origin===csrfSafeOrigin)origin=u.origin;}else if(location.hostname==='localhost'||location.hostname==='127.0.0.1')origin=location.origin;}catch{}
  const localAdmin=origin===location.origin && ['localhost','127.0.0.1'].includes(location.hostname);
  $('#local-admin').hidden=!localAdmin;
  const lang=(en,cs)=>document.documentElement.lang==='cs'?cs:en;let session=null,adminKey=null,verified=false;
  const accountForm=$('#account-form'),adminForm=$('#admin-login'),settingsForm=$('#admin-settings'),accountStatus=$('#account-status'),serverStatus=$('#server-status'),adminStatus=$('#admin-status'),results=$('#server-results');
  const setStatus=(element,message,type='')=>{element.textContent=message;element.classList.remove('error-text','success-text');if(type)element.classList.add(type+'-text');};
  const lock=(form,disabled)=>form.querySelectorAll('input,button,select').forEach(element=>element.disabled=disabled);
  const modes=['Freeroam','Jobs','Racing','Minigames'];
  const activities=['Jobs','Apartments','Garages','Racing','Minigames'];
  const text=(v,max,empty=false)=>typeof v==='string'&&(empty||v.trim().length>0)&&Array.from(v).length<=max&&!/[\u0000-\u001f\u007f-\u009f]/.test(v);
  function verifiedDirectory(data){
    const s=Array.isArray(data?.servers)&&data.servers.length===1?data.servers[0]:null;
    if(!s||s.id!=='official-community'||s.mode!=='Freeroam'||s.persistent!==true||s.campaign!==false||s.equalPlayerAccess!==true||s.playerOperators!==false||s.privilegedTrainer!==false||
       !text(s.name,64)||!text(s.description,280,true)||!text(s.reason,280,true)||!Number.isInteger(s.maxPlayers)||s.maxPlayers<1||s.maxPlayers>4||
       typeof s.online!=='boolean'||typeof s.joinable!=='boolean'||!(s.players===null||(Number.isInteger(s.players)&&s.players>=0&&s.players<=s.maxPlayers))||
       (!s.online&&(s.joinable||s.players!==null))||(s.joinable&&s.players===null)||!Array.isArray(s.plannedActivities)||s.plannedActivities.length!==activities.length||!activities.every(a=>s.plannedActivities.includes(a)))throw new Error('Invalid directory');
    return s;
  }
  async function call(path,{method='GET',body,bearer}={}){
    if(!origin)throw new Error(lang('The public API is not configured.','Veřejné API zatím není nakonfigurované.'));
    const response=await fetch(origin+path,{method,headers:{...(body===undefined?{}:{'Content-Type':'application/json'}),...(bearer?{Authorization:`Bearer ${bearer}`}:{})},body:body===undefined?undefined:JSON.stringify(body),credentials:'omit',redirect:'error',cache:'no-store',signal:AbortSignal.timeout(8000)});
    if(!response.ok)throw Object.assign(new Error(response.status===401?lang('Invalid credentials or expired session.','Neplatné údaje nebo vypršelá relace.'):response.status===409?lang('Username unavailable.','Uživatelské jméno není dostupné.'):response.status===429?lang('Too many requests. Try later.','Příliš mnoho požadavků. Zkus to později.'):lang('Request failed.','Požadavek selhal.')),{status:response.status});
    if(response.headers.get('content-type')?.split(';')[0].trim().toLowerCase()!=='application/json'||Number(response.headers.get('content-length'))>65536||!response.body)throw new Error('Invalid response');
    const reader=response.body.getReader(), chunks=[];let size=0;
    try{for(;;){const {done,value}=await reader.read();if(done)break;size+=value.byteLength;if(size>65536)throw new Error('Response too large');chunks.push(value);}}
    finally{await reader.cancel().catch(()=>{});reader.releaseLock();}
    const bytes=new Uint8Array(size);let offset=0;for(const chunk of chunks){bytes.set(chunk,offset);offset+=chunk.byteLength;}
    return JSON.parse(new TextDecoder('utf-8',{fatal:true}).decode(bytes));
  }
  function row(server){const article=document.createElement('article');article.className='browser-row';const icon=document.createElement('span');icon.className='server-emblem';icon.textContent='LL';const desc=document.createElement('div');desc.className='server-desc';const name=document.createElement('strong');name.textContent=server.name;const info=document.createElement('p');info.textContent=[server.description,server.mode,server.online&&Number.isInteger(server.players)?`${server.players}/${server.maxPlayers}`:''].filter(Boolean).join(' · ');desc.append(name,info);const status=document.createElement('span');status.className='state-pill muted-state';status.textContent=server.online===true?(server.joinable===true?lang('AVAILABLE','DOSTUPNÝ'):lang('ONLINE · ENTRY CLOSED','ONLINE · VSTUP UZAVŘEN')):server.online===false?lang('OFFLINE','OFFLINE'):lang('NOT VERIFIED','NEOVĚŘENO');if(server.online===true&&server.joinable===true)status.classList.add('success-text');article.append(icon,desc,status);return article;}
  const security=$('#security'),passwordForm=$('#password-form'),preferenceForm=$('#preference-form');
  let registrationOpen=false,busy=false,revision=0;
  function controls(){
    lock(accountForm,busy||!verified);
    accountForm.querySelector('[value=register]').disabled=busy||!verified||!registrationOpen;
    lock(security,busy||!session||!verified);
    lock(preferenceForm,busy||!session||!verified);
    $('[data-logout]').disabled=busy;
    lock(adminForm,!verified||!localAdmin);
  }
  function forget(){
    session=null;
    security.open=false;
    passwordForm.reset();preferenceForm.reset();
    $('#account-name').textContent='';
    $('#account-user').hidden=true;
    accountForm.hidden=false;
    controls();
  }
  function setReady(value){
    verified=value;
    controls();
    if(!value){
      passwordForm.reset();
      accountForm.elements.password.value='';
      if(!session)setStatus(accountStatus,lang('Account service unavailable.','Služba účtů je nedostupná.'));
    }else if(!session){
      setStatus(accountStatus,registrationOpen?lang('Register or sign in.','Zaregistruj se nebo se přihlas.'):
        lang('Registration closed. Existing users can sign in.','Registrace je uzavřená. Stávající uživatelé se mohou přihlásit.'));
    }
  }
  async function refresh(){
    const current=++revision;
    results.replaceChildren();verified=false;registrationOpen=false;controls();
    if(!origin){
      results.append(row({name:'LibertyLink Community',description:lang('Public play has not been verified','Veřejná hra nebyla ověřena')}));
      setStatus(serverStatus,lang('No confirmed public servers.','Žádný potvrzený veřejný server.'));
      setReady(false);
      return;
    }
    try{
      const health=await call('/health');
      if(health.status!=='ok'||health.service!=='libertylink-community'||health.version!==1||typeof health.registrationOpen!=='boolean')throw new Error('Unsupported service');
      const data=await call('/v1/servers');
      if(current!==revision)return;
      const official=verifiedDirectory(data);
      registrationOpen=health.registrationOpen;
      results.append(row(official));
      setStatus(serverStatus,lang('Directory updated.','Seznam aktualizován.'),'success');
      setReady(true);
    }catch{
      if(current!==revision)return;
      setStatus(serverStatus,lang('Directory unavailable.','Seznam je nedostupný.'),'error');
      setReady(false);
    }
  }
  accountForm.addEventListener('submit',async e=>{
    e.preventDefault();
    if(busy||!verified||!e.submitter||session)return;
    const fields=new FormData(accountForm),action=e.submitter.value;
    if(action!=='login'&&!(action==='register'&&registrationOpen))return;
    busy=true;
    controls();
    accountForm.elements.password.value='';
    try{
      const data=await call(action==='login'?'/v1/login':'/v1/accounts',{method:'POST',body:{username:fields.get('username'),password:fields.get('password')}});
      if(typeof data.token!=='string'||!/^[A-Za-z0-9_-]{43}$/.test(data.token)||!(/^[a-f0-9]{32}$/.test(data.account?.id||''))||
         data.account?.username?.toLowerCase()!==fields.get('username').toLowerCase()||!modes.includes(data.preferredMode)||data.expiresIn!==604800)throw new Error('Invalid account response');
      const profile=await call('/v1/me',{bearer:data.token});
      if(profile.id!==data.account.id||profile.username!==data.account.username||!modes.includes(profile.preferredMode))throw new Error('Invalid account identity');
      session=data.token;
      $('#account-name').textContent=profile.username;
      preferenceForm.elements.preferredMode.value=profile.preferredMode;
      accountForm.hidden=true;
      $('#account-user').hidden=false;
      setStatus(accountStatus,lang('Signed in.','Přihlášeno.'),'success');
    }catch(error){setStatus(accountStatus,error.message,'error');}
    finally{busy=false;controls();}
  });
  async function sessionAction(route,body){
    if(busy||!session)return;
    busy=true;
    controls();
    passwordForm.reset();
    try{
      const result=await call('/v1/'+route,{method:'POST',bearer:session,body});
      if(route==='logout'?result.ok!==true:result.signedOut!==true)throw new Error('Invalid response');
      forget();
      setStatus(accountStatus,route==='password'?lang('Password changed. Sign in again.','Heslo změněno. Přihlas se znovu.'):
        lang('Signed out.','Odhlášeno.'),'success');
    }catch(error){
      const uncertainPassword=route==='password'&&(!error.status||error.status>=500);
      if(route==='logout'||route==='logout-all'||uncertainPassword||error.status===401)forget();
      setStatus(accountStatus,route==='logout'?lang('Signed out locally. Server logout unconfirmed.','Místně odhlášeno. Server odhlášení nepotvrdil.'):
        route==='logout-all'?lang('Signed out locally. All-device revocation unconfirmed.','Místně odhlášeno. Ostatní zařízení nepotvrzena.'):
        uncertainPassword?lang('Password change unconfirmed. Sign in again.','Změna hesla nepotvrzena. Přihlas se znovu.'):
        error.status===401?lang('Session expired. Sign in again.','Relace vypršela. Přihlas se znovu.'):error.message,'error');
    }finally{busy=false;controls();}
  }
  preferenceForm.addEventListener('submit',async e=>{
    e.preventDefault();if(busy||!verified||!session)return;
    const preferredMode=preferenceForm.elements.preferredMode.value;
    if(!modes.includes(preferredMode))return;
    busy=true;controls();
    try{const result=await call('/v1/me',{method:'PATCH',bearer:session,body:{preferredMode}});
      if(result.preferredMode!==preferredMode)throw new Error('Invalid preference response');
      setStatus(accountStatus,lang('Preference saved.','Aktivita uložena.'),'success');
    }catch(error){if(error.status===401)forget();setStatus(accountStatus,error.status===401?lang('Session expired. Sign in again.','Relace vypršela. Přihlas se znovu.'):lang('Preference not confirmed. Sign in again to refresh.','Uložení aktivity nepotvrzeno. Přihlas se znovu.'),'error');}
    finally{busy=false;controls();}
  });
  passwordForm.addEventListener('submit',e=>{
    e.preventDefault();
    if(verified)sessionAction('password',Object.fromEntries(new FormData(passwordForm)));
  });
  $('[data-logout]').addEventListener('click',()=>sessionAction('logout'));
  $('[data-logout-all]').addEventListener('click',()=>sessionAction('logout-all'));
  adminForm.addEventListener('submit',async e=>{e.preventDefault();if(!verified||!localAdmin)return;const entered=adminForm.elements.key.value;try{const data=await call('/v1/admin/settings',{bearer:entered});adminKey=entered;for(const field of ['name','description','mode','maxPlayers'])settingsForm.elements[field].value=data[field];settingsForm.elements.allowRegistration.checked=data.allowRegistration;adminForm.hidden=true;settingsForm.hidden=false;setStatus(adminStatus,lang('Settings loaded.','Nastavení načteno.'),'success');}catch(e){setStatus(adminStatus,e.message,'error');}finally{adminForm.elements.key.value='';}});
  settingsForm.addEventListener('submit',async e=>{e.preventDefault();if(!localAdmin||!adminKey||!verified)return;const f=settingsForm.elements;try{await call('/v1/admin/settings',{method:'PATCH',bearer:adminKey,body:{name:f.name.value,description:f.description.value,mode:f.mode.value,maxPlayers:Number(f.maxPlayers.value),allowRegistration:f.allowRegistration.checked}});setStatus(adminStatus,lang('Saved.','Uloženo.'),'success');await refresh();}catch(e){setStatus(adminStatus,e.message,'error');}});
  $('[data-admin-lock]').addEventListener('click',()=>{adminKey=null;settingsForm.hidden=true;adminForm.hidden=false;setStatus(adminStatus,'');});$('[data-refresh]').addEventListener('click',refresh);document.addEventListener('libertylink-language',refresh);refresh();
})();
