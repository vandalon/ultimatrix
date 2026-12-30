function busy(t){if(document.getElementById('busy'))return;var d=document.createElement('div');d.id='busy';d.className='busy';d.innerHTML='<div><i class="spin"></i><p>'+t+'</p></div>';document.body.appendChild(d)}
addEventListener('submit',function(e){if(/\/wifi$/.test(e.target.getAttribute('action')||''))busy('Scanning for networks…')});
addEventListener('click',function(e){var a=e.target.closest&&e.target.closest('a');if(a&&/\/wifi$/.test(a.getAttribute('href')||''))busy('Scanning for networks…')});
addEventListener('pageshow',function(){var b=document.getElementById('busy');if(b)b.remove()});

addEventListener('DOMContentLoaded',function(){var h=document.getElementById('hidden'),s=document.getElementById('s');if(!h||!s)return;var l=document.querySelector('label[for=s]');
function f(){s.style.display=h.checked?'':'none';if(l)l.style.display=h.checked?'':'none';if(!h.checked)s.value=''}h.addEventListener('change',f);f()});

addEventListener('DOMContentLoaded',function(){document.querySelectorAll('.msg').forEach(function(m){
if(!/Saving Credentials/.test(m.textContent))return;
function link(u){return '<a href="'+u+'" target="_blank" rel="noopener">'+u+'</a> (<a href="#" data-copy="'+u+'">copy</a>)'}
var intro=document.querySelector('.portal-intro');if(intro)intro.style.display='none';
function show(ip){m.innerHTML='<b>Wi-Fi saved.</b><br>The clock will restart soon. Reconnect to your normal Wi-Fi, then open '+link('http://ultimatrix.local/')+(ip?' or '+link('http://'+ip+'/'):'')+'.'}
show('');m.addEventListener('click',function(e){var u=e.target.getAttribute('data-copy');if(!u)return;e.preventDefault();var t=document.createElement('textarea');t.value=u;document.body.appendChild(t);t.select();try{if(document.execCommand('copy'))e.target.textContent='copied'}catch(_){}t.remove()});
var attempts=0,timer=setInterval(function(){if(++attempts>30){clearInterval(timer);return}fetch('/setup-ip',{cache:'no-store'}).then(function(r){return r.text()}).then(function(ip){if(!/^\d+\.\d+\.\d+\.\d+$/.test(ip))return;show(ip);clearInterval(timer)}).catch(function(){})},1000)
})});
