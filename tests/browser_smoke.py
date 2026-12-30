"""Exercise the real UI using Edge headless and an isolated localhost server."""
from pathlib import Path
import sys, tempfile, threading, subprocess, shutil, re
sys.path.insert(0,str(Path(__file__).resolve().parents[1]))
from visualizer import Handler, ThreadingHTTPServer


# 仅在测试服务增加 /probe：用同源 iframe 调用真实页面的 go()，从最终 DOM 读结果，
# 而非直接断言 API 响应。这也覆盖了页面选择运行模式、渲染 AST 和显示诊断的路径。
class Probe(Handler):
    def do_GET(self):
        if self.path != '/probe': return super().do_GET()
        self.reply(200, '''<meta charset=utf-8><iframe src="/"></iframe><pre id="result"></pre><script>
        document.querySelector('iframe').onload=async function(){try{
          const w=this.contentWindow, el=id=>w.document.getElementById(id);
          this.width=1200; if(!el('sample').querySelector('[value=control]')) await w.init();
          for(const [name,needle] of [['control','7'],['bad_read_position',':2:12: error:'],['repeated_runtime','30']]){
            el('sample').value=name; await el('load').onclick(); el('stdin').value=name==='repeated_runtime'?'3 5':''; await w.go(false);
            if(el('sample').value!==name || !el('output').textContent.includes(needle))throw Error('demo '+name);
            if(name==='bad_read_position' && ['tokens','ast','ir','cfg','assembly'].some(k=>el(k).textContent.trim()))throw Error('stale result');
          }
          if(el('cfg').closest('section').getBoundingClientRect().top!==el('semantic').closest('section').getBoundingClientRect().top)throw Error('desktop layout');
          el('sample').value='typed_values'; await el('load').onclick();
          for(const [raw,input,expected] of [[false,'0.5','2.5,66,1,1'],[true,'-0.5','1.5,66,0,1']]){
            el('stdin').value=input; await w.go(raw);
            if(el('output').textContent.trim().split(/\\s+/).join(',')!==expected || !el('ast').textContent.includes('float'))throw Error(el('output').textContent);
          }
          el('source').value=await (await fetch('/example/bad_read_position')).text(); await w.go(false);
          if(!el('output').textContent.includes(':2:12: error:'))throw Error('missing diagnostic');
          result.textContent='PASS';
        }catch(e){result.textContent='FAIL '+e.message}};</script>''','text/html; charset=utf-8')

if __name__=='__main__':
    edge=r'C:\Program Files (x86)\Microsoft\Edge\Application\msedge.exe'
    profile=tempfile.mkdtemp(); server=ThreadingHTTPServer(('127.0.0.1',0),Probe)
    threading.Thread(target=server.serve_forever,daemon=True).start()
    try:
        p=subprocess.run([edge,'--headless','--disable-gpu','--no-first-run','--user-data-dir='+profile,'--dump-dom','--virtual-time-budget=60000',f'http://127.0.0.1:{server.server_port}/probe'],capture_output=True,timeout=90)
        match=re.search(rb'<pre id="result">(.*?)</pre>',p.stdout,re.S)
        assert match and match[1]==b'PASS',(match[1] if match else p.stderr[-500:]); print('browser smoke passed')
    finally:
        server.shutdown();server.server_close();shutil.rmtree(profile,ignore_errors=True)
