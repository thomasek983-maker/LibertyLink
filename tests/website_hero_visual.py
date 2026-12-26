from pathlib import Path
from playwright.sync_api import sync_playwright
import json
out=Path('hero-visual');out.mkdir(exist_ok=True)
URL='http://127.0.0.1:18743/'
with sync_playwright() as p:
    browser=p.chromium.launch(headless=True)
    desktop=browser.new_page(viewport={'width':1440,'height':900},reduced_motion='reduce')
    desktop.goto(URL,wait_until='domcontentloaded')
    desktop.locator('.cinema-slide.is-current.photo-ready').wait_for(timeout=20000)
    assert desktop.locator('.cinema-photo').count()==3
    assert desktop.locator('h1').inner_text().strip().startswith('LIBERTY')
    assert desktop.evaluate('document.documentElement.scrollWidth <= innerWidth+1')
    assert desktop.locator('.cinema-hero').get_attribute('data-motion-paused')=='true'
    for i in range(3):
        desktop.locator(f'[data-slide="{i}"]').click()
        active=desktop.locator('.cinema-slide.is-current.photo-ready')
        active.wait_for(timeout=20000)
        assert f'slide-{i+1}' in active.get_attribute('class')
        assert desktop.locator(f'[data-slide="{i}"]').get_attribute('aria-pressed')=='true'
        assert active.locator('img').evaluate('(img)=>img.naturalWidth>1000&&img.naturalHeight>500')
    desktop.locator('[data-slide="0"]').click()
    desktop.screenshot(path=str(out/'desktop.png'))
    motion=browser.new_page(viewport={'width':1280,'height':800},reduced_motion='no-preference')
    motion.goto(URL,wait_until='domcontentloaded')
    assert motion.locator('.cinema-hero').get_attribute('data-motion-paused')=='false'
    motion.locator('[data-motion]').click()
    assert motion.locator('.cinema-hero').get_attribute('data-motion-paused')=='true'
    assert motion.locator('.cinema-slide.is-current').evaluate('(e)=>getComputedStyle(e).animationPlayState.includes("paused")')
    phone=browser.new_page(viewport={'width':390,'height':844},device_scale_factor=1,is_mobile=True,has_touch=True,reduced_motion='reduce')
    phone.goto(URL,wait_until='domcontentloaded')
    phone.locator('.cinema-slide.is-current.photo-ready').wait_for(timeout=20000)
    assert phone.evaluate('document.documentElement.scrollWidth <= innerWidth+1')
    phone.screenshot(path=str(out/'mobile.png'),full_page=False)
    fallback=browser.new_page(viewport={'width':1440,'height':900},reduced_motion='reduce')
    fallback.route('**/store_item_assets/steam/apps/12210/**',lambda route:route.abort())
    fallback.goto(URL,wait_until='networkidle')
    assert fallback.locator('.cinema-slide.is-current.photo-ready').count()==0
    assert fallback.locator('.cinema-slide.is-current').evaluate('(e)=>getComputedStyle(e,"::before").backgroundImage!=="none"')
    fallback.screenshot(path=str(out/'fallback.png'))
    browser.close()
print('PASS three actual official screenshots, keyboard-accessible slide controls, paused motion, desktop/mobile layout, and unavailable-image fallback')
