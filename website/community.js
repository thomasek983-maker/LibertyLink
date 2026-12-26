(() => {
  const $ = selector => document.querySelector(selector);
  const lang = (en, cs) => document.documentElement.lang === 'cs' ? cs : en;
  const config = window.LIBERTYLINK_COMMUNITY;
  const accountsEnabled = config?.accountsEnabled === true;
  let origin = null;
  try {
    const url = new URL(config?.apiOrigin);
    if (url.protocol === 'https:' && url.origin === config.apiOrigin) origin = url.origin;
  } catch { /* An empty or invalid origin leaves the portal offline. */ }

  const accountForm = $('#account-form'), accountStatus = $('#account-status');
  const passwordForm = $('#password-form'), security = $('#security');
  const serverStatus = $('#server-status'), results = $('#server-results');
  let registrationOpen = false, verified = false, busy = false, revision = 0, session = null;
  const canAuthenticate = () => accountsEnabled && verified;
  const setStatus = (element, message, type = '') => {
    element.textContent = message;
    element.classList.remove('error-text', 'success-text');
    if (type) element.classList.add(type + '-text');
  };
  const lock = (form, disabled) => form.querySelectorAll('input,button').forEach(field => field.disabled = disabled);

  async function call(path, {method = 'GET', body, bearer} = {}) {
    const read = method === 'GET' && ['/health', '/v1/servers'].includes(path) &&
      body === undefined && bearer === undefined;
    const write = canAuthenticate() && method === 'POST' &&
      ['/v1/login', '/v1/accounts', '/v1/password', '/v1/logout', '/v1/logout-all'].includes(path) &&
      (path !== '/v1/accounts' || registrationOpen);
    if (!origin || !(read || write)) throw new Error(lang('Action unavailable.', 'Akce není dostupná.'));
    const response = await fetch(origin + path, {
      method, credentials: 'omit', redirect: 'error', cache: 'no-store',
      referrerPolicy: 'no-referrer', signal: AbortSignal.timeout(8000),
      headers: {
        ...(body === undefined ? {} : {'Content-Type':'application/json'}),
        ...(bearer ? {Authorization:'Bearer ' + bearer} : {})
      },
      body: body === undefined ? undefined : JSON.stringify(body)
    });
    const data = await response.json();
    if (!response.ok) throw Object.assign(new Error(data.error || 'HTTP ' + response.status), {status:response.status});
    return data;
  }

  function row(server) {
    const article = document.createElement('article');
    article.className = 'browser-row';
    const icon = document.createElement('span');
    icon.className = 'server-emblem';
    icon.textContent = 'LL';
    const desc = document.createElement('div');
    desc.className = 'server-desc';
    const name = document.createElement('strong');
    name.textContent = server.name;
    const info = document.createElement('p');
    const count = server.online && Number.isSafeInteger(server.players) && server.players >= 0 &&
      Number.isSafeInteger(server.maxPlayers) && server.maxPlayers > 0 && server.players <= server.maxPlayers
      ? server.players + '/' + server.maxPlayers : '';
    info.textContent = [typeof server.description === 'string' ? server.description : '', server.mode, count]
      .filter(Boolean).join(' · ');
    desc.append(name, info);
    const status = document.createElement('span');
    status.className = 'state-pill muted-state';
    status.textContent = !server.online ? 'OFFLINE' : server.joinable
      ? lang('AVAILABLE','DOSTUPNÝ') : lang('CLOSED','UZAVŘENO');
    if (server.online && server.joinable) status.classList.add('success-text');
    article.append(icon, desc, status);
    return article;
  }

  function controls() {
    const locked = busy || !canAuthenticate();
    lock(accountForm, locked || !!session);
    accountForm.querySelector('[value=register]').disabled = locked || !!session || !registrationOpen;
    lock(security, locked || !session);
    $('[data-logout]').disabled = busy || !accountsEnabled || !session;
  }

  function accountState() {
    controls();
    if (!canAuthenticate()) {
      passwordForm.reset();
      accountForm.reset();
      setStatus(accountStatus, !accountsEnabled
        ? lang('Sign-in and registration are disabled.', 'Přihlášení i registrace jsou vypnuté.')
        : lang('Account service unavailable.', 'Služba účtů je nedostupná.'));
    } else if (session) {
      setStatus(accountStatus, lang('Signed in.', 'Přihlášeno.'), 'success');
    } else {
      setStatus(accountStatus, registrationOpen ? lang('Register or sign in.', 'Zaregistruj se nebo se přihlas.')
        : lang('Registration closed. Existing users can sign in.', 'Registrace je uzavřená. Stávající uživatelé se mohou přihlásit.'));
    }
  }

  async function refresh() {
    const current = ++revision;
    verified = registrationOpen = false;
    controls();
    results.replaceChildren();
    if (!origin) {
      setStatus(serverStatus, lang('Directory not connected. Game status unknown.', 'Seznam není připojený. Stav hry není známý.'));
      accountState();
      return;
    }
    setStatus(serverStatus, lang('Checking the directory…', 'Ověřuji seznam…'));
    try {
      const health = await call('/health');
      if (current !== revision) return;
      if (health.status !== 'ok' || health.service !== 'libertylink-community' || health.version !== 1)
        throw new Error('Unsupported service');
      const data = await call('/v1/servers');
      if (current !== revision) return;
      const official = Array.isArray(data.servers) && data.servers.filter(s => s?.id === 'official-community');
      if (!official || official.length !== 1) throw new Error('Missing or ambiguous official listing');
      const server = official[0];
      if (server.mode !== 'Freeroam' || typeof server.name !== 'string' || !server.name.trim() ||
          typeof server.online !== 'boolean' || typeof server.joinable !== 'boolean' ||
          (!server.online && server.joinable)) throw new Error('Invalid directory');
      results.append(row(server));
      verified = true;
      registrationOpen = health.registrationOpen === true;
      setStatus(serverStatus, !server.online
        ? lang('Directory connected. Public game offline.', 'Seznam je připojený. Veřejná hra je offline.')
        : lang('Directory connected.', 'Seznam je připojený.'), 'success');
    } catch {
      if (current !== revision) return;
      setStatus(serverStatus, lang('Directory unavailable. Game status unknown.', 'Seznam je nedostupný. Stav hry není známý.'), 'error');
    }
    accountState();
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
  accountForm.addEventListener('submit',async e=>{
    e.preventDefault();
    if(busy||!canAuthenticate()||!e.submitter||session)return;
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
    if(!accountsEnabled||busy||!session)return;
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
    if(canAuthenticate())sessionAction('password',Object.fromEntries(new FormData(passwordForm)));
  });
  $('[data-logout]').addEventListener('click',()=>sessionAction('logout'));
  $('[data-logout-all]').addEventListener('click',()=>sessionAction('logout-all'));
  $('[data-refresh]').addEventListener('click', refresh);
  document.addEventListener('libertylink-language', refresh);
  refresh();
})();
