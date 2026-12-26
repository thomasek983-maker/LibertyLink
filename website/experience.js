(() => {
  const reduced=window.matchMedia('(prefers-reduced-motion: reduce)');
  const slides=[...document.querySelectorAll('.cinema-slide')];
  const dots=[...document.querySelectorAll('[data-slide]')];
  const hero=document.querySelector('.cinema-hero');
  for(const image of document.querySelectorAll('.cinema-photo')){
    const mark=()=>image.closest('.cinema-slide')?.classList.toggle('photo-ready',image.complete&&image.naturalWidth>0);
    image.addEventListener('load',mark);image.addEventListener('error',mark);mark();
  }
  const motion=document.querySelector('[data-motion]');
  let current=0,timer=null,paused=reduced.matches;
  function select(index){current=index;slides.forEach((s,i)=>s.classList.toggle('is-current',i===index));dots.forEach((d,i)=>{d.classList.toggle('is-active',i===index);d.setAttribute('aria-pressed',String(i===index));});}
  function updateTimer(){clearInterval(timer);timer=null;if(hero)hero.dataset.motionPaused=String(paused||document.hidden);if(slides.length&&!paused&&!document.hidden)timer=setInterval(()=>select((current+1)%slides.length),6500);if(motion){motion.textContent=paused?'▶':'Ⅱ';motion.setAttribute('aria-label',paused?'Resume slideshow':'Pause slideshow');}}
  dots.forEach((d,i)=>d.addEventListener('click',()=>{select(i);updateTimer();}));motion?.addEventListener('click',()=>{paused=!paused;updateTimer();});document.addEventListener('visibilitychange',updateTimer);reduced.addEventListener('change',()=>{paused=reduced.matches;updateTimer();});updateTimer();
  if(!reduced.matches&&'IntersectionObserver' in window){document.documentElement.classList.add('reveal-pending');const observer=new IntersectionObserver(entries=>entries.forEach(e=>{if(e.isIntersecting){e.target.classList.add('revealed');observer.unobserve(e.target);}}),{threshold:.12});document.querySelectorAll('.reveal').forEach(e=>observer.observe(e));}
})();
