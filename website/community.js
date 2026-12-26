(() => {
  const $=selector=>document.querySelector(selector);const csrfSafeOrigin=window.LIBERTYLINK_COMMUNITY_API_ORIGIN;
  let origin=null;try{if(csrfSafeOrigin){const u=new URL(csrfSafeOrigin);if(u.protocol==='https:'&&u.origin===csrfSafeOrigin)origin=u.origin;}else if(location.hostname==='localhost'||location.hostname==='127.0.0.1')origin=location.origin;}catch{}
  const localAdmin=origin===location.origin && ['localhost','127.0.0.1'].includes(location.hostname);
  $('#local-admin').hidden=!localAdmin;
  const lang=(en,cs)=>document.documentElement.lang==='cs'?cs:en;let session=null,adminKey=null,verified=false;
  const accountForm=$('#account-form'),adminForm=$('#admin-login'),settingsForm=$('#admin-settings'),accountStatus=$('#account-status'),serverStatus=$('#server-status'),adminStatus=$('#admin-status'),results=$('#server-results');
  const setStatus=(element,message,type='')=>{element.textContent=message;element.classList.remove('error-text','success-text');if(type)element.classList.add(type+'-text');};
  const lock=(form,disabled)=>form.querySelectorAll('input,button,select').forEach(element=>element.disabled=disabled);
  async function call(path,{method='GET',body,bearer}={}){if(!origin)throw new Error(lang('The public API is not configured.','Veřejné API zatím není nakonfigurované.'));const response=await fetch(origin+path,{method,headers:{...(body===undefined?{}:{'Content-Type':'application/json'}),...(bearer?{Authorization:`Bearer ${bearer}`}:{})},body:body===undefined?undefined:JSON.stringify(body),credentials:'omit',redirect:'error',cache:'no-store',signal:AbortSignal.timeout(8000)});const data=await response.json();if(!response.ok)throw Object.assign(new Error(data.error||`HTTP ${response.status}`),{status:response.status});return data;}
  function row(server){const article=document.createElement('article');article.className='browser-row';const icon=document.createElement('span');icon.className='server-emblem';icon.textContent='LL';const desc=document.createElement('div');desc.className='server-desc';const name=document.createElement('strong');name.textContent=server.name;const info=document.createElement('p');info.textContent=[server.description,server.mode,server.online&&Number.isInteger(server.players)?`${server.players}/${server.maxPlayers}`:''].filter(Boolean).join(' · ');desc.append(name,info);const status=document.createElement('span');status.className='state-pill muted-state';status.textContent=server.online===true&&server.joinable===true?lang('AVAILABLE','DOSTUPNÝ'):lang('OFFLINE','OFFLINE');if(server.online===true&&server.joinable===true)status.classList.add('success-text');article.append(icon,desc,status);return article;}
  const security=$('#security'),passwordForm=$('#password-form');
  let registrationOpen=false,busy=false,revision=0;
  function controls(){
    lock(accountForm,busy||!verified);
    accountForm.querySelector('[value=register]').disabled=busy||!verified||!registrationOpen;
    lock(security,busy||!session||!verified);
    $('[data-logout]').disabled=busy;
    lock(adminForm,!verified||!localAdmin);
  }
  function forget(){
    session=null;
    security.open=false;
    passwordForm.reset();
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
      setStatus(accountStatus,lang('Account service unavailable.','Služba účtů je nedostupná.'));
    }else if(!session){
      setStatus(accountStatus,registrationOpen?lang('Register or sign in.','Zaregistruj se nebo se přihlas.'):
        lang('Registration closed. Existing users can sign in.','Registrace je uzavřená. Stávající uživatelé se mohou přihlásit.'));
    }
  }
  async function refresh(){
    const current=++revision;
    results.replaceChildren();
    if(!origin){
      results.append(row({name:'LibertyLink Community',description:lang('Public play is offline','Veřejná hra je offline'),online:false,joinable:false}));
      setStatus(serverStatus,lang('No confirmed public servers.','Žádný potvrzený veřejný server.'));
      setReady(false);
      return;
    }
    try{
      const health=await call('/health');
      if(health.status!=='ok'||health.service!=='libertylink-community'||health.version!==1)throw new Error('Unsupported service');
      const data=await call('/v1/servers');
      if(current!==revision)return;
      if(!Array.isArray(data.servers)||!data.servers.some(s=>s?.id==='official-community'&&s.mode==='Freeroam'&&typeof s.name==='string'))throw new Error('Invalid directory');
      registrationOpen=health.registrationOpen===true;
      for(const s of data.servers)if(typeof s?.name==='string'&&(s.id!=='official-community'||s.mode==='Freeroam'))results.append(row(s));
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
      if(typeof data.token!=='string'||!/^[A-Za-z0-9_-]{43}$/.test(data.token)||
         data.account?.username?.toLowerCase()!==fields.get('username').toLowerCase())throw new Error('Invalid account response');
      session=data.token;
      $('#account-name').textContent=data.account.username;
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
      if(route==='logout'||error.status===401)forget();
      setStatus(accountStatus,route==='logout'?lang('Signed out locally. Server logout unconfirmed.','Místně odhlášeno. Server odhlášení nepotvrdil.'):
        error.status===401?lang('Session expired. Sign in again.','Relace vypršela. Přihlas se znovu.'):error.message,'error');
    }finally{busy=false;controls();}
  }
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
