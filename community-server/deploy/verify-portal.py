"""Optional Playwright regression. Local disposable database and accounts only."""
import os,subprocess,tempfile,secrets,socket
from pathlib import Path
from playwright.sync_api import sync_playwright
with tempfile.TemporaryDirectory() as d, sync_playwright() as pw:
    with socket.socket() as sock:
        sock.bind(('127.0.0.1',0))
        port=sock.getsockname()[1]
    key=secrets.token_urlsafe(32)
    env={k:v for k,v in os.environ.items() if not k.startswith('LL_')}
    root=Path(__file__).resolve().parent.parent
    s=subprocess.Popen(['node',root/'server.mjs'],env={**env,'LL_COMMUNITY_DATABASE':d+'/db','LL_COMMUNITY_ADMIN_KEY':key,'LL_COMMUNITY_PORT':str(port)},stdout=subprocess.PIPE)
    try:
        assert b'127.0.0.1' in s.stdout.readline()
        b=pw.chromium.launch(executable_path=os.environ.get('LL_TEST_CHROMIUM'))
        page=b.new_page()
        page.set_default_timeout(4500)
        errors=[]
        page.on('pageerror',lambda e: errors.append(e))
        page.route('https://**/*',lambda route:route.abort())
        page.goto(f'http://127.0.0.1:{port}/community.html',wait_until='domcontentloaded')
        for action in ['register','login']:
            page.fill('#account-form input[name=username]','LocalTester')
            page.fill('#account-form input[name=password]','local test only 123')
            page.click('[value='+action+']')
            page.wait_for_selector('#account-user')
            assert page.inner_text('#account-name')=='LocalTester'
            page.click('[data-logout]')
            page.wait_for_selector('#account-form')
            print(action,'and logout OK')
        def signin(password):
            page.fill('#account-form input[name=password]',password)
            page.click('[value=login]')
            page.wait_for_selector('#account-user')
            page.click('#security summary')
        signin('local test only 123')
        page.fill('[name=currentPassword]','local test only 123')
        page.fill('[name=newPassword]','second local password')
        page.click('#password-form button')
        page.wait_for_selector('#account-form')
        signin('second local password')
        page.click('[data-logout-all]')
        page.wait_for_selector('#account-form')
        print('password change, new login, global logout OK')
        page.click('#local-admin summary')
        page.fill('#admin-login input',key)
        page.click('#admin-login button')
        page.fill('#admin-settings input[name=name]','Local Directory Test')
        page.click('#admin-settings button.button-primary')
        page.wait_for_selector('#server-results :text("Local Directory Test")')
        print('admin and directory OK')
        page.uncheck('[name=allowRegistration]')
        page.click('#admin-settings button.button-primary')
        page.wait_for_selector('[value=register]:disabled')
        assert page.is_enabled('[value=login]')
        signin('second local password')
        page.route('**/v1/logout',lambda r:r.abort())
        page.click('[data-logout]')
        page.wait_for_selector('#account-form')
        assert 'unconfirmed' in page.inner_text('#account-status')
        print('closed registration, login and offline logout OK')
        assert not errors
        b.close()
    finally:
        s.terminate();s.wait()
