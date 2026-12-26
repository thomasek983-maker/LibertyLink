(() => {
  const $ = selector => document.querySelector(selector);
  const localHost = ['localhost','127.0.0.1'].includes(location.hostname);
  const configured = window.LIBERTYLINK_COMMUNITY_API_ORIGIN;
  let origin = null;
  try {
    if (typeof configured === 'string' && configured) {
      const u = new URL(configured);
      if (u.protocol === 'https:' && configured === u.origin) origin = u.origin;
    } else if (configured === '' && localHost && ['http:','https:'].includes(location.protocol)) {
      // Only the documented local preview can infer its own API origin.
      origin = location.origin;
    }
  } catch {}
  const localAdmin = localHost && origin === location.origin;
  $('#local-admin').hidden = !localAdmin;
  const lang = (en,cs) => document.documentElement.lang === 'cs' ? cs : en;
  const accountForm = $('#account-form'), adminForm = $('#admin-login'), settingsForm = $('#admin-settings');
  const accountStatus = $('#account-status'), serverStatus = $('#server-status'), adminStatus = $('#admin-status'), results = $('#server-results');
  const registerButton = accountForm.querySelector('button[value="register"]');
  const logoutButton = $('[data-logout]'), security = $('#security'), passwordForm = $('#password-form'), preferenceForm = $('#preference-form');
  const recoveryManage=$('#recovery-manage'), recoveryReset=$('#recovery-reset');
  const recoveryManageForm=$('#recovery-manage-form'), recoveryResetForm=$('#recovery-reset-form');
  const recoveryManageStatus=$('#recovery-manage-status'), recoveryResetStatus=$('#recovery-reset-status');
  const recoveryReceipt=$('#recovery-receipt'), recoveryCode=$('#recovery-code'), recoveryCopy=$('#recovery-copy');
  let session = null, adminKey = null, verified = false, registrationOpen = false;
  let generation = 0, authBusy = false, logoutBusy = false, adminBusy = false, accountBusy = false, accountVerified = false;
  const modes = ['Freeroam','Jobs','Racing','Minigames'];
  const setStatus = (element,message,type='') => {
    element.textContent = message;
    element.classList.remove('error-text','success-text');
    if (type) element.classList.add(type+'-text');
  };
  const lock = (form,disabled) => form.querySelectorAll('input,button,select').forEach(element => element.disabled = disabled);
  const object = value => value !== null && typeof value === 'object' && !Array.isArray(value);
  const boundedText = (value,max,empty=false) => typeof value === 'string' &&
    Array.from(value).length <= max && (empty || !!value.trim()) && !/[\u0000-\u001f\u007f-\u009f]/.test(value);
  const integer = (value,min,max) => Number.isInteger(value) && value >= min && value <= max;
  const activities = ['Jobs','Apartments','Garages','Racing','Minigames'];
  function directory(health,data) {
    if (!object(health) || health.status !== 'ok' || health.service !== 'libertylink-community' ||
        health.version !== 1 || typeof health.registrationOpen !== 'boolean' ||
        !object(data) || !Array.isArray(data.servers) || data.servers.length !== 1) throw new Error('contract');
    const s = data.servers[0];
    if (!object(s) || s.id !== 'official-community' || s.mode !== 'Freeroam' ||
        s.persistent !== true || s.campaign !== false || s.equalPlayerAccess !== true ||
        s.playerOperators !== false || s.privilegedTrainer !== false ||
        !boundedText(s.name,64) || !boundedText(s.description,280,true) || !boundedText(s.reason,280,true) ||
        !integer(s.maxPlayers,1,4) || typeof s.online !== 'boolean' || typeof s.joinable !== 'boolean' ||
        !(s.players === null || integer(s.players,0,s.maxPlayers)) ||
        (!s.online && (s.players !== null || s.joinable)) || (s.joinable && s.players === null) ||
        !Array.isArray(s.plannedActivities) || s.plannedActivities.length !== activities.length ||
        !activities.every(activity => s.plannedActivities.includes(activity))) throw new Error('contract');
    return {registrationOpen:health.registrationOpen,server:{
      name:s.name,description:s.description,mode:s.mode,maxPlayers:s.maxPlayers,
      online:s.online,players:s.players,joinable:s.joinable,reason:s.reason
    }};
  }
  async function call(path,{method='GET',body,bearer,privateResponse=false}={}) {
    if (!origin) throw new Error('configuration');
    const response = await fetch(origin+path,{
      method,headers:{...(body===undefined?{}:{'Content-Type':'application/json'}),...(bearer?{Authorization:'Bearer '+bearer}:{})},
      body:body===undefined?undefined:JSON.stringify(body),credentials:'omit',redirect:'error',cache:'no-store',referrerPolicy:'no-referrer',
      signal:AbortSignal.timeout(8000)
    });
    if (!response.ok) {const error = new Error('http');error.status=response.status;throw error;}
    if(privateResponse&&!response.headers.get('cache-control')?.split(',').some(value=>value.trim().toLowerCase()==='no-store'))throw new Error('contract');
    if (response.headers.get('content-type')?.split(';')[0].trim().toLowerCase() !== 'application/json' ||
        Number(response.headers.get('content-length')) > 32768 || !response.body) throw new Error('contract');
    const reader=response.body.getReader(), chunks=[];let size=0;
    try{for(;;){const {done,value}=await reader.read();if(done)break;size+=value.byteLength;if(size>32768)throw new Error('contract');chunks.push(value);}}
    finally{await reader.cancel().catch(()=>{});reader.releaseLock();}
    const bytes=new Uint8Array(size);let offset=0;for(const chunk of chunks){bytes.set(chunk,offset);offset+=chunk.byteLength;}
    try{return JSON.parse(new TextDecoder('utf-8',{fatal:true}).decode(bytes));}catch{throw new Error('contract');}
  }
  function authError(error) {
    if (error.status === 401) return lang('Invalid login or expired session.','Neplatné přihlášení nebo vypršelá relace.');
    if (error.status === 403) return lang('Request denied. Registration may be closed.','Požadavek byl odmítnut. Registrace může být uzavřena.');
    if (error.status === 409) return lang('Username is unavailable.','Uživatelské jméno není dostupné.');
    if (error.status === 429) return lang('Too many requests. Try again later.','Příliš mnoho požadavků. Zkus to později.');
    if (error.status === 400) return lang('Check the username and password requirements.','Zkontroluj požadavky na jméno a heslo.');
    return lang('The account request could not be verified.','Požadavek na účet se nepodařilo ověřit.');
  }
  function row(server) {
    const article = document.createElement('article');article.className='browser-row';
    const icon = document.createElement('span');icon.className='server-emblem';icon.textContent='LL';
    const desc = document.createElement('div');desc.className='server-desc';
    const name = document.createElement('strong');name.textContent=server.name;
    const info = document.createElement('p');
    info.textContent=[server.description,server.mode,server.online&&Number.isInteger(server.players)?server.players+'/'+server.maxPlayers:'',server.reason].filter(Boolean).join(' · ');
    desc.append(name,info);
    const status = document.createElement('span');status.className='state-pill muted-state';
    status.textContent=server.online===true ? (server.joinable?lang('AVAILABLE','DOSTUPNÝ'):lang('ONLINE · ENTRY CLOSED','ONLINE · VSTUP UZAVŘEN')) : server.online===false?lang('OFFLINE','OFFLINE'):lang('NOT VERIFIED','NEOVĚŘENO');
    if (server.online&&server.joinable) status.classList.add('success-text');
    article.append(icon,desc,status);return article;
  }
  function accountReady(){return !!session&&verified&&accountVerified&&Date.now()<session.expiresAt&&!accountBusy&&!logoutBusy&&!recoveryBusy;}
  function controls() {
    lock(accountForm,!verified||authBusy||logoutBusy||recoveryBusy||!!session);
    registerButton.disabled = registerButton.disabled || !registrationOpen;
    logoutButton.disabled = logoutBusy || accountBusy || recoveryBusy;
    lock(preferenceForm,!accountReady());
    lock(security,!accountReady());
    const manageVisible=recoveryAvailable()&&!!session&&accountVerified&&Date.now()<session.expiresAt;
    const resetVisible=recoveryAvailable()&&!session;
    recoveryManage.hidden=!manageVisible;recoveryReset.hidden=!resetVisible;
    if(!recoveryReceipt.hidden&&(!manageVisible||!recoveryManage.open||Date.now()>=receiptExpiresAt))clearRecovery();
    lock(recoveryManageForm,!manageVisible||!accountReady());
    lock(recoveryResetForm,!resetVisible||authBusy||logoutBusy||accountBusy||recoveryBusy);
    recoveryCopy.disabled=recoveryReceipt.hidden||!manageVisible||!accountReady()||!recoveryManage.open;
    lock(adminForm,!verified||!localAdmin||adminBusy);
    lock(settingsForm,!verified||!localAdmin||!adminKey||adminBusy);
    settingsForm.elements.mode.disabled = true;
    $('[data-admin-lock]').disabled = adminBusy;
  }
  function setReady(value,open=false) {
    verified=value;registrationOpen=value&&open;
    if(!value){recoveryEnabled=false;clearRecovery({close:true});}
    controls();
    if (session&&!value) {accountVerified=false;setStatus(accountStatus,lang('Directory verification is pending; this account has not been rechecked.','Ověřování služby probíhá; tento účet ještě nebyl znovu ověřen.'));}
    if (!session&&!authBusy&&!logoutBusy) {
      if (!value) setStatus(accountStatus,lang('Public accounts unavailable. Hosting setup is pending.','Veřejné účty nejsou dostupné. Čeká se na hosting.'));
      else if (!registrationOpen) setStatus(accountStatus,lang('Registration is closed. Existing accounts can sign in.','Registrace je uzavřena. Stávající účty se mohou přihlásit.'));
      else setStatus(accountStatus,lang('Register or sign in to your account.','Zaregistruj se nebo se přihlas.'));
    }
  }
  async function refresh() {
    const request = ++generation, interruptedRecovery=recoveryBusy;
    results.replaceChildren();accountVerified=false;setReady(false);
    if (!origin) {
      results.append(row({name:'LibertyLink Community',description:lang('Official community project; gameplay not yet verified','Oficiální komunitní projekt; hra zatím nebyla ověřena')}));
      setStatus(serverStatus,lang('No public LibertyLink servers are confirmed online.','Žádný veřejný LibertyLink server není potvrzen online.'));
      return;
    }
    setStatus(serverStatus,lang('Checking the configured directory…','Ověřuji nakonfigurovaný seznam…'));
    try {
      const health=await call('/health');
      if (request!==generation) return;
      const data=await call('/v1/servers');
      if (request!==generation) return;
      const state=directory(health,data);
      results.append(row(state.server));
      setStatus(serverStatus,lang('Directory updated from the configured API.','Seznam aktualizován z nakonfigurovaného API.'),'success');
      setReady(true,state.registrationOpen);
      // A token may have been revoked by another client using the same account.
      // Recheck identity only after current service verification.
      const current=session;
      if (current) {
        try {
          const profile=await call('/v1/me',{bearer:current.token});
          if(!profileMatches(profile,current))throw new Error('contract');
          if(request===generation&&session===current){
            accountVerified=true;preferenceForm.elements.preferredMode.value=profile.preferredMode;controls();
            setStatus(accountStatus,lang('Signed in.','Přihlášeno.'),'success');
          }
        }catch(error) {
          if(request===generation&&session===current){
            accountVerified=false;
            if(error.status===401||error.message==='contract')forgetSession();else controls();
            setStatus(accountStatus,session?lang('Account verification unavailable. Refresh to continue.','Ověření účtu nedostupné. Pro pokračování obnov seznam.'):
              lang('The session is no longer verified. Sign in again.','Relace již není ověřená. Přihlas se znovu.'),'error');
          }
        }
      }
      await checkRecoveryCapability(request,interruptedRecovery);
    } catch {
      if (request!==generation) return;
      setStatus(serverStatus,lang('Could not verify the live directory.','Nelze ověřit živý seznam.'),'error');
      setReady(false);
    }
  }
  // Recovery capability and receipt are deliberately ephemeral. A refresh,
  // identity transition, hidden page or closed panel invalidates any pending
  // UI result; a response from that older context cannot reveal a secret.
  let recoveryEnabled=false,recoveryBusy=false,recoveryEpoch=0,receiptTimer=null,receiptExpiresAt=0;
  const exact=(value,key,expected)=>object(value)&&Object.keys(value).length===1&&Object.hasOwn(value,key)&&value[key]===expected;
  const canonicalRecoveryCode=value=>typeof value==='string'&&value.length===43&&/^[A-Za-z0-9_-]{42}[AEIMQUYcgkosw048]$/.test(value);
  const wellFormedPassword=value=>typeof value==='string'&&!Array.from(value).some(ch=>ch.length===1&&ch.charCodeAt(0)>=0xd800&&ch.charCodeAt(0)<=0xdfff);
  const recoveryCurrentPassword=value=>wellFormedPassword(value)&&value.length>0&&new TextEncoder().encode(value).length<=128;
  const recoveryNewPassword=value=>recoveryCurrentPassword(value)&&Array.from(value).length>=12;
  const recoveryAvailable=()=>!!origin&&verified&&recoveryEnabled;
  function clearRecovery({close=false}={}){
    ++recoveryEpoch;
    // A mutation interrupted before its result is known requires a fresh
    // capability check before another request, not an automatic retry.
    if(recoveryBusy){
      recoveryEnabled=false;
      if(verified)setStatus(accountStatus,lang("Recovery request interrupted. It may have completed; refresh before using recovery again.","Požadavek na obnovu byl přerušen. Mohl proběhnout; před další obnovou obnov seznam."),"error");
    }
    if(receiptTimer!==null){window.clearTimeout(receiptTimer);receiptTimer=null;}
    receiptExpiresAt=0;recoveryCode.textContent='';recoveryReceipt.hidden=true;recoveryCopy.disabled=true;
    recoveryManageForm.reset();recoveryResetForm.reset();
    setStatus(recoveryManageStatus,'');setStatus(recoveryResetStatus,'');
    if(close){recoveryManage.open=false;recoveryReset.open=false;}
  }
  function revealRecoveryCode(code,current){
    recoveryCode.textContent=code;
    receiptExpiresAt=Math.min(Date.now()+60000,current.expiresAt);
    recoveryReceipt.hidden=false;
    const stamp=recoveryEpoch;
    receiptTimer=window.setTimeout(()=>{
      if(stamp!==recoveryEpoch)return;
      clearRecovery();controls();
      if(recoveryAvailable()&&session===current)setStatus(recoveryManageStatus,lang('The displayed code was cleared. If you did not save it, generate a replacement while signed in.','Zobrazený kód byl skryt. Pokud sis ho neuložil, vytvoř nový kód, dokud jsi přihlášen.'),'error');
    },Math.max(0,receiptExpiresAt-Date.now()));
  }
  async function checkRecoveryCapability(request,interruptedRecovery){
    if(request!==generation||!verified||!origin)return;
    try{
      const result=await call('/v1/recovery');
      if(request!==generation||!verified)return;
      recoveryEnabled=!interruptedRecovery&&!recoveryBusy&&exact(result,'enabled',true);
      if(interruptedRecovery)setStatus(accountStatus,lang('Recovery request interrupted. It may have completed; refresh again after it settles.','Požadavek na obnovu byl přerušen. Mohl proběhnout; po dokončení obnov seznam znovu.'),'error');
    }catch{
      if(request!==generation||!verified)return;
      recoveryEnabled=false; // 404 is the normal opt-out response.
    }
    controls();
  }

  const usernameValid = value => typeof value==='string' && /^[A-Za-z0-9_-]{3,24}$/.test(value);
  function checkedSession(data,expected) {
    if (!object(data)||!object(data.account)||!usernameValid(data.account.username)||
        data.account.username.toLowerCase()!==expected.toLowerCase()||
        typeof data.account.id!=='string'||!/^[a-f0-9]{32}$/.test(data.account.id)||
        typeof data.token!=='string'||!/^[A-Za-z0-9_-]{43}$/.test(data.token)||
        !integer(data.expiresIn,1,604800)||!['Freeroam','Jobs','Racing','Minigames'].includes(data.preferredMode)) throw new Error('contract');
    return {token:data.token,id:data.account.id,username:data.account.username,expiresAt:Date.now()+data.expiresIn*1000};
  }
  function profileMatches(profile,expected) {
    return object(profile)&&profile.id===expected.id&&profile.username===expected.username&&
      ['Freeroam','Jobs','Racing','Minigames'].includes(profile.preferredMode)&&Date.now()<expected.expiresAt;
  }
  function forgetSession() {
    session=null;accountVerified=false;clearRecovery({close:true});passwordForm.reset();preferenceForm.reset();security.open=false;
    $('#account-name').textContent='';$('#account-user').hidden=true;accountForm.hidden=false;controls();
  }
  accountForm.addEventListener('submit',async e=>{
    e.preventDefault();
    const action=e.submitter?.value;
    if (!verified||authBusy||logoutBusy||recoveryBusy||session||!['login','register'].includes(action)||(action==='register'&&!registrationOpen)) return;
    const fields=new FormData(accountForm),username=fields.get('username'),password=fields.get('password');
    if (!usernameValid(username)||typeof password!=='string'||(action==='register'?Array.from(password).length:password.length)<12||new TextEncoder().encode(password).length>128) {
      setStatus(accountStatus,authError({status:400}),'error');return;
    }
    const request=generation;
    clearRecovery({close:true});authBusy=true;controls();
    try {
      const data=await call(action==='login'?'/v1/login':'/v1/accounts',{method:'POST',body:{username,password}});
      const next=checkedSession(data,username);
      let profile;
      if (request===generation&&verified) {
        profile=await call('/v1/me',{bearer:next.token});
        if (!profileMatches(profile,next)) throw new Error('contract');
      }
      if (request!==generation||!verified) {
        setStatus(accountStatus,lang('The verification changed. The request may have completed; verify again before retrying.','Ověření se změnilo. Požadavek mohl proběhnout; před opakováním znovu ověř službu.'),'error');
        return;
      }
      clearRecovery({close:true});session=next;accountVerified=true;preferenceForm.elements.preferredMode.value=profile.preferredMode;
      $('#account-name').textContent=next.username;accountForm.hidden=true;$('#account-user').hidden=false;
      setStatus(accountStatus,lang('Signed in.','Přihlášeno.'),'success');
    } catch(error) {
      setStatus(accountStatus,authError(error),'error');
    } finally {accountForm.elements.password.value='';authBusy=false;controls();}
  });
  logoutButton.addEventListener('click',async()=>{
    if (!session||logoutBusy||accountBusy||recoveryBusy) return;
    const old=session;logoutBusy=true;forgetSession();
    try {
      const data=await call('/v1/logout',{method:'POST',bearer:old.token});
      if (!object(data)||data.ok!==true) throw new Error('contract');
      setStatus(accountStatus,lang('Signed out.','Odhlášeno.'),'success');
    } catch {
      setStatus(accountStatus,lang('Signed out on this page. Server revocation could not be confirmed.','Na této stránce jsi odhlášen. Zrušení relace na serveru se nepodařilo potvrdit.'),'error');
    } finally {logoutBusy=false;controls();}
  });
  preferenceForm.addEventListener('submit',async e=>{
    e.preventDefault();if(!accountReady()){controls();return;}
    const preferredMode=preferenceForm.elements.preferredMode.value, current=session, request=generation;
    if(!modes.includes(preferredMode))return;accountBusy=true;controls();
    try{
      const result=await call('/v1/me',{method:'PATCH',bearer:current.token,body:{preferredMode}});
      if(!object(result)||result.preferredMode!==preferredMode||session!==current||request!==generation)throw new Error('contract');
      setStatus(accountStatus,lang('Preference saved.','Aktivita uložena.'),'success');
    }catch(error){
      if(session===current){if(error.status===401)forgetSession();else accountVerified=false;}
      setStatus(accountStatus,error.status===401?authError(error):lang('Preference not confirmed. Refresh before retrying.','Uložení aktivity nepotvrzeno. Před opakováním obnov seznam.'),'error');
    }finally{accountBusy=false;controls();}
  });
  async function revokeAll(route,body){
    if(!accountReady()){controls();return;}
    const current=session;clearRecovery({close:true});accountBusy=true;passwordForm.reset();controls();
    try{
      const result=await call('/v1/'+route,{method:'POST',bearer:current.token,body});
      if(!object(result)||result.signedOut!==true)throw new Error('contract');
      if(session===current)forgetSession();
      setStatus(accountStatus,route==='password'?lang('Password changed. Sign in again.','Heslo změněno. Přihlas se znovu.'):lang('Signed out everywhere.','Odhlášeno na všech zařízeních.'),'success');
    }catch(error){
      const uncertain=route==='logout-all'||error.status===401||!error.status||error.status>=500;
      if(uncertain&&session===current)forgetSession();
      setStatus(accountStatus,route==='logout-all'?lang('Signed out locally. All-device revocation unconfirmed.','Místně odhlášeno. Ostatní zařízení nepotvrzena.'):
        uncertain?lang('Password change unconfirmed. Sign in again.','Změna hesla nepotvrzena. Přihlas se znovu.'):authError(error),'error');
    }finally{accountBusy=false;controls();}
  }
  passwordForm.addEventListener('submit',e=>{
    e.preventDefault();const fields=Object.fromEntries(new FormData(passwordForm));passwordForm.reset();
    if(!accountReady()){controls();return;}
    const encoder=new TextEncoder();const wellFormed=value=>typeof value==='string'&&!Array.from(value).some(ch=>ch.length===1&&ch.charCodeAt(0)>=0xd800&&ch.charCodeAt(0)<=0xdfff);
    if(typeof fields.currentPassword!=='string'||!fields.currentPassword||!wellFormed(fields.currentPassword)||encoder.encode(fields.currentPassword).length>128||!wellFormed(fields.newPassword)||fields.currentPassword===fields.newPassword||Array.from(fields.newPassword).length<12||encoder.encode(fields.newPassword).length>128){setStatus(accountStatus,lang('Check the password requirements.','Zkontroluj požadavky na heslo.'),'error');return;}
    void revokeAll('password',{currentPassword:fields.currentPassword,newPassword:fields.newPassword});
  });
  $('[data-logout-all]').addEventListener('click',()=>void revokeAll('logout-all'));
  recoveryManageForm.addEventListener('submit',async e=>{
    e.preventDefault();
    const action=e.submitter?.value,current=session,request=generation;
    const allowed=recoveryAvailable()&&accountReady()&&recoveryManage.open&&document.visibilityState!=='hidden';
    const fields=new FormData(recoveryManageForm),currentPassword=fields.get('currentPassword'),confirmed=fields.has('confirm');
    clearRecovery();
    if(!allowed||!current||!['generate','revoke'].includes(action)){controls();return;}
    if(!confirmed||!recoveryCurrentPassword(currentPassword)){
      setStatus(recoveryManageStatus,lang('Enter your current password and confirm the operation.','Zadej současné heslo a potvrď operaci.'),'error');controls();return;
    }
    const stamp=recoveryEpoch;
    recoveryBusy=true;controls();
    const currentContext=()=>request===generation&&stamp===recoveryEpoch&&recoveryAvailable()&&session===current&&accountVerified&&Date.now()<current.expiresAt&&recoveryManage.open&&document.visibilityState!=='hidden';
    try{
      const result=await call(action==='generate'?'/v1/recovery/generate':'/v1/recovery/revoke',{method:'POST',bearer:current.token,body:{currentPassword},privateResponse:true});
      if(!currentContext()){clearRecovery();return;}
      if(action==='generate'){
        if(!object(result)||Object.keys(result).length!==1||!Object.hasOwn(result,'recoveryCode')||!canonicalRecoveryCode(result.recoveryCode))throw new Error('contract');
        revealRecoveryCode(result.recoveryCode,current);
        setStatus(recoveryManageStatus,lang('Replacement code generated. Save it privately now.','Nový kód byl vytvořen. Ulož si ho soukromě.'),'success');
      }else{
        if(!exact(result,'revoked',true))throw new Error('contract');
        setStatus(recoveryManageStatus,lang('Recovery code revoked.','Záchranný kód byl zrušen.'),'success');
      }
    }catch(error){
      if(!currentContext()){clearRecovery();return;}
      if(error.status===401){
        forgetSession();
        setStatus(accountStatus,lang('Your session could not be verified. Sign in again.','Relaci se nepodařilo ověřit. Přihlas se znovu.'),'error');
      }else if(!error.status||error.status>=500||error.status===404){
        clearRecovery(); // result uncertain or capability withdrawn
        setStatus(accountStatus,lang('Recovery operation not confirmed. It may have completed; refresh before trying again.','Operace obnovy nebyla potvrzena. Mohla proběhnout; před dalším pokusem obnov seznam.'),'error');
      }else setStatus(recoveryManageStatus,error.status===429?lang('Too many requests. Try again later.','Příliš mnoho požadavků. Zkus to později.'):lang('Recovery request denied. Check your current password.','Požadavek na obnovu byl odmítnut. Zkontroluj současné heslo.'),'error');
    }finally{recoveryBusy=false;controls();}
  });
  recoveryResetForm.addEventListener('submit',async e=>{
    e.preventDefault();
    const allowed=recoveryAvailable()&&!session&&!authBusy&&!logoutBusy&&!accountBusy&&!recoveryBusy&&recoveryReset.open&&document.visibilityState!=='hidden';
    const fields=new FormData(recoveryResetForm);
    const username=fields.get('username'),code=fields.get('recoveryCode'),newPassword=fields.get('newPassword'),confirmation=fields.get('confirmPassword');
    clearRecovery();
    if(!allowed){controls();return;}
    if(!usernameValid(username)||!canonicalRecoveryCode(code)||!recoveryNewPassword(newPassword)||newPassword!==confirmation){
      setStatus(recoveryResetStatus,lang('Check your username, recovery code and matching new passwords.','Zkontroluj uživatelské jméno, záchranný kód a shodu nových hesel.'),'error');controls();return;
    }
    const request=generation,stamp=recoveryEpoch;
    recoveryBusy=true;controls();
    const currentContext=()=>request===generation&&stamp===recoveryEpoch&&recoveryAvailable()&&!session&&recoveryReset.open&&document.visibilityState!=='hidden';
    try{
      const result=await call('/v1/recovery/reset',{method:'POST',body:{username,recoveryCode:code,newPassword},privateResponse:true});
      if(!currentContext()){clearRecovery();return;}
      if(!exact(result,'signedOut',true))throw new Error('contract');
      accountForm.reset();
      setStatus(recoveryResetStatus,lang('Password reset. The code was consumed; sign in with your new password.','Heslo bylo obnoveno. Kód byl spotřebován; přihlas se novým heslem.'),'success');
      setStatus(accountStatus,lang('Sign in with your new LibertyLink password.','Přihlas se novým heslem LibertyLink.'),'success');
    }catch(error){
      if(!currentContext()){clearRecovery();return;}
      if(!error.status||error.status>=500||error.status===404){
        clearRecovery();
        setStatus(accountStatus,lang('Password reset not confirmed. It may have completed; refresh and try signing in before retrying recovery.','Obnova hesla nebyla potvrzena. Mohla proběhnout; obnov seznam a nejprve zkus přihlášení, než zopakuješ obnovu.'),'error');
      }else setStatus(recoveryResetStatus,error.status===429?lang('Too many requests. Try again later.','Příliš mnoho požadavků. Zkus to později.'):lang('Recovery denied. Check the username, code and new password.','Obnova byla odmítnuta. Zkontroluj uživatelské jméno, kód a nové heslo.'),'error');
    }finally{recoveryBusy=false;controls();}
  });
  recoveryCopy.addEventListener('click',async()=>{
    if(recoveryReceipt.hidden||!recoveryAvailable()||!accountReady()||!recoveryManage.open||Date.now()>=receiptExpiresAt||document.visibilityState==='hidden'){
      clearRecovery();controls();return;
    }
    const stamp=recoveryEpoch,code=recoveryCode.textContent;
    if(!canonicalRecoveryCode(code)){clearRecovery();controls();return;}
    try{
      if(!navigator.clipboard?.writeText)throw new Error('clipboard');
      await navigator.clipboard.writeText(code);
      if(stamp===recoveryEpoch&&!recoveryReceipt.hidden)setStatus(recoveryManageStatus,lang('Copied deliberately. Store safely and clear the clipboard.','Kód byl zkopírován. Bezpečně ho ulož a vymaž schránku.'),'success');
    }catch{
      if(stamp===recoveryEpoch&&!recoveryReceipt.hidden)setStatus(recoveryManageStatus,lang('Clipboard unavailable; select the displayed code yourself.','Schránka není dostupná; označ zobrazený kód ručně.'),'error');
    }
  });
  // Clearing on collapse, tab hide, history navigation and pagehide prevents
  // restoration of a displayed receipt from the back-forward cache.
  for(const panel of [recoveryManage,recoveryReset]){
    // Clear as soon as a user activates a closing summary; toggle also
    // covers keyboard/API state changes and is a fallback for other clients.
    panel.querySelector('summary').addEventListener('click',()=>{if(panel.open){clearRecovery();controls();}});
    panel.addEventListener('toggle',()=>{if(!panel.open&&!panel.hidden){clearRecovery();controls();}});
  }
  document.addEventListener('visibilitychange',()=>{
    if(document.visibilityState==='hidden'){clearRecovery();controls();}
  });
  window.addEventListener('pagehide',()=>{clearRecovery({close:true});controls();});
  window.addEventListener('pageshow',e=>{if(e.persisted)void refresh();});
  window.addEventListener('hashchange',()=>{clearRecovery({close:true});controls();});
  window.addEventListener('popstate',()=>{clearRecovery({close:true});controls();});

  adminForm.addEventListener('submit',async e=>{
    e.preventDefault();if(!verified||!localAdmin||adminBusy)return;
    const entered=adminForm.elements.key.value;const request=generation;adminBusy=true;controls();
    try{
      const data=await call('/v1/admin/settings',{bearer:entered});
      if(request!==generation||!verified||!object(data)||!boundedText(data.name,64)||!boundedText(data.description,280,true)||
         data.mode!=='Freeroam'||!integer(data.maxPlayers,1,4)||typeof data.allowRegistration!=='boolean')throw new Error('contract');
      adminKey=entered;for(const field of ['name','description','mode','maxPlayers'])settingsForm.elements[field].value=data[field];
      settingsForm.elements.allowRegistration.checked=data.allowRegistration;adminForm.hidden=true;settingsForm.hidden=false;
      setStatus(adminStatus,lang('Settings loaded.','Nastavení načteno.'),'success');
    }catch{setStatus(adminStatus,lang('Could not load administration settings.','Nelze načíst nastavení správy.'),'error');}
    finally{adminForm.elements.key.value='';adminBusy=false;controls();}
  });
  settingsForm.addEventListener('submit',async e=>{
    e.preventDefault();if(!localAdmin||!adminKey||!verified||adminBusy)return;
    const f=settingsForm.elements;adminBusy=true;controls();
    try{
      await call('/v1/admin/settings',{method:'PATCH',bearer:adminKey,body:{name:f.name.value,description:f.description.value,mode:'Freeroam',maxPlayers:Number(f.maxPlayers.value),allowRegistration:f.allowRegistration.checked}});
      setStatus(adminStatus,lang('Saved.','Uloženo.'),'success');await refresh();
    }catch{setStatus(adminStatus,lang('Could not save administration settings.','Nelze uložit nastavení správy.'),'error');}
    finally{adminBusy=false;controls();}
  });
  $('[data-admin-lock]').addEventListener('click',()=>{if(adminBusy)return;adminKey=null;settingsForm.hidden=true;adminForm.hidden=false;setStatus(adminStatus,'');controls();});
  $('[data-refresh]').addEventListener('click',refresh);
  document.addEventListener('libertylink-language',refresh);
  refresh();
})();
