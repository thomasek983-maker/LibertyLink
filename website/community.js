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
  const logoutButton = $('[data-logout]');
  let session = null, adminKey = null, verified = false, registrationOpen = false;
  let generation = 0, authBusy = false, logoutBusy = false, adminBusy = false;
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
  async function call(path,{method='GET',body,bearer}={}) {
    if (!origin) throw new Error('configuration');
    const response = await fetch(origin+path,{
      method,headers:{...(body===undefined?{}:{'Content-Type':'application/json'}),...(bearer?{Authorization:'Bearer '+bearer}:{})},
      body:body===undefined?undefined:JSON.stringify(body),credentials:'omit',redirect:'error',cache:'no-store',
      signal:AbortSignal.timeout(8000)
    });
    if (!response.ok) {const error = new Error('http');error.status=response.status;throw error;}
    const raw = await response.text();
    if (raw.length > 32768) throw new Error('contract');
    return JSON.parse(raw);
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
    status.textContent=server.online ? (server.joinable?lang('AVAILABLE','DOSTUPNÝ'):lang('ONLINE · CLOSED','ONLINE · UZAVŘENÝ')) : lang('OFFLINE','OFFLINE');
    if (server.online&&server.joinable) status.classList.add('success-text');
    article.append(icon,desc,status);return article;
  }
  function controls() {
    lock(accountForm,!verified||authBusy||logoutBusy||!!session);
    registerButton.disabled = registerButton.disabled || !registrationOpen;
    logoutButton.disabled = logoutBusy;
    lock(adminForm,!verified||!localAdmin||adminBusy);
    lock(settingsForm,!verified||!localAdmin||!adminKey||adminBusy);
    settingsForm.elements.mode.disabled = true;
    $('[data-admin-lock]').disabled = adminBusy;
  }
  function setReady(value,open=false) {
    verified=value;registrationOpen=value&&open;
    controls();
    if (session&&!value) setStatus(accountStatus,lang('Directory verification is pending; this account has not been rechecked.','Ověřování služby probíhá; tento účet ještě nebyl znovu ověřen.'));
    if (!session&&!authBusy&&!logoutBusy) {
      if (!value) setStatus(accountStatus,lang('Public accounts unavailable. Hosting setup is pending.','Veřejné účty nejsou dostupné. Čeká se na hosting.'));
      else if (!registrationOpen) setStatus(accountStatus,lang('Registration is closed. Existing accounts can sign in.','Registrace je uzavřena. Stávající účty se mohou přihlásit.'));
      else setStatus(accountStatus,lang('Register or sign in to your account.','Zaregistruj se nebo se přihlas.'));
    }
  }
  async function refresh() {
    const request = ++generation;
    results.replaceChildren();setReady(false);
    if (!origin) {
      results.append(row({name:'LibertyLink Community',description:lang('Official community project; gameplay not hosted yet','Oficiální komunitní projekt; hra zatím není hostována'),online:false,joinable:false}));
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
          if(request===generation&&session===current)setStatus(accountStatus,lang('Signed in.','Přihlášeno.'),'success');
        }catch {
          if(request===generation&&session===current){
            forgetSession();
            setStatus(accountStatus,lang('The session is no longer verified. Sign in again.','Relace již není ověřená. Přihlas se znovu.'),'error');
          }
        }
      }
    } catch {
      if (request!==generation) return;
      setStatus(serverStatus,lang('Could not verify the live directory.','Nelze ověřit živý seznam.'),'error');
      setReady(false);
    }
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
    session=null;$('#account-name').textContent='';$('#account-user').hidden=true;accountForm.hidden=false;controls();
  }
  accountForm.addEventListener('submit',async e=>{
    e.preventDefault();
    const action=e.submitter?.value;
    if (!verified||authBusy||logoutBusy||session||!['login','register'].includes(action)||(action==='register'&&!registrationOpen)) return;
    const fields=new FormData(accountForm),username=fields.get('username'),password=fields.get('password');
    if (!usernameValid(username)||typeof password!=='string'||(action==='register'?Array.from(password).length:password.length)<12||new TextEncoder().encode(password).length>128) {
      setStatus(accountStatus,authError({status:400}),'error');return;
    }
    const request=generation;
    authBusy=true;controls();
    try {
      const data=await call(action==='login'?'/v1/login':'/v1/accounts',{method:'POST',body:{username,password}});
      const next=checkedSession(data,username);
      if (request===generation&&verified) {
        const profile=await call('/v1/me',{bearer:next.token});
        if (!profileMatches(profile,next)) throw new Error('contract');
      }
      if (request!==generation||!verified) {
        setStatus(accountStatus,lang('The verification changed. The request may have completed; verify again before retrying.','Ověření se změnilo. Požadavek mohl proběhnout; před opakováním znovu ověř službu.'),'error');
        return;
      }
      session=next;$('#account-name').textContent=next.username;accountForm.hidden=true;$('#account-user').hidden=false;
      setStatus(accountStatus,lang('Signed in.','Přihlášeno.'),'success');
    } catch(error) {
      setStatus(accountStatus,authError(error),'error');
    } finally {accountForm.elements.password.value='';authBusy=false;controls();}
  });
  logoutButton.addEventListener('click',async()=>{
    if (!session||logoutBusy) return;
    const old=session;logoutBusy=true;forgetSession();
    try {
      const data=await call('/v1/logout',{method:'POST',bearer:old.token});
      if (!object(data)||data.ok!==true) throw new Error('contract');
      setStatus(accountStatus,lang('Signed out.','Odhlášeno.'),'success');
    } catch {
      setStatus(accountStatus,lang('Signed out on this page. Server revocation could not be confirmed.','Na této stránce jsi odhlášen. Zrušení relace na serveru se nepodařilo potvrdit.'),'error');
    } finally {logoutBusy=false;controls();}
  });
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
