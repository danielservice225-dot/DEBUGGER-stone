import base64,json,os,re,subprocess,sys,time,select
adapter,program,source=sys.argv[1],os.path.abspath(sys.argv[2]),os.path.abspath(sys.argv[3])
p=subprocess.Popen([adapter],stdin=subprocess.PIPE,stdout=subprocess.PIPE,stderr=subprocess.PIPE,bufsize=0)
seq=1; q=[]
def send(cmd,args=None):
 global seq
 n=seq;seq+=1;b=json.dumps({'seq':n,'type':'request','command':cmd,'arguments':args or {}}).encode();p.stdin.write(b'Content-Length: '+str(len(b)).encode()+b'\r\n\r\n'+b);p.stdin.flush();return n
def readn(n):
 d=b''
 while len(d)<n:
  x=p.stdout.read(n-len(d))
  if not x: raise RuntimeError('LLDB-DAP closed')
  d+=x
 return d
def recv(t=20):
 if not select.select([p.stdout],[],[],t)[0]: raise RuntimeError('DAP timeout')
 h={}
 while 1:
  l=p.stdout.readline()
  if l in (b'\r\n',b'\n'): break
  k,v=l.decode().split(':',1);h[k.lower()]=v.strip()
 return json.loads(readn(int(h['content-length'])))
def response(n):
 end=time.time()+25
 while time.time()<end:
  m=recv(max(.1,end-time.time()))
  if m.get('type')=='response' and m.get('request_seq')==n:
   if not m.get('success'): raise RuntimeError('DAP failure: '+json.dumps(m,sort_keys=True)+'; stderr='+p.stderr.read1(4096).decode(errors='replace'))
   return m.get('body',{})
  q.append(m)
 raise RuntimeError('Missing response '+str(n))
def event(name,pred=lambda b:True):
 end=time.time()+25
 while time.time()<end:
  for i,m in enumerate(q):
   if m.get('type')=='event' and m.get('event')==name and pred(m.get('body',{})): return q.pop(i)['body']
  m=recv(max(.1,end-time.time()))
  if m.get('type')=='event' and m.get('event')==name and pred(m.get('body',{})): return m.get('body',{})
  q.append(m)
 raise RuntimeError('Missing event '+name)
try:
 caps=response(send('initialize',{'clientID':'DEBUGGER-stone-ci','adapterID':'lldb','linesStartAt1':True,'columnsStartAt1':True,'pathFormat':'path','supportsVariableType':True}))
 response(send('launch',{'program':program,'cwd':os.path.dirname(program),'args':[],'stopOnEntry':True}));event('initialized');response(send('configurationDone'));event('stopped')
 tid=response(send('threads'))['threads'][0]['id'];frame=response(send('stackTrace',{'threadId':tid,'startFrame':0,'levels':24}))['stackFrames'][0]
 scopes=response(send('scopes',{'frameId':frame['id']}))['scopes'];rs=next((s for s in scopes if 'register' in s.get('name','').lower()),None)
 if not rs: raise RuntimeError('No Registers scope: '+repr([s.get('name') for s in scopes]))
 regs=response(send('variables',{'variablesReference':rs['variablesReference']}))['variables']
 if not regs: raise RuntimeError('Empty Registers scope')
 reg=next((v for v in regs if v.get('name','').lower() in ('rax','eax')),None)
 if not reg: raise RuntimeError('No writable x86 general-purpose register found: '+repr([v.get('name') for v in regs]))
 regname=reg['name'];regvalue=reg['value'].split()[0]
 setreg=response(send('setExpression',{'expression':'
 if not bp.get('breakpoints') or not bp['breakpoints'][0].get('verified'): raise RuntimeError('Breakpoint not verified: '+repr(bp))
 response(send('continue',{'threadId':tid}));event('stopped',lambda b:b.get('reason')=='breakpoint')
 tid=response(send('threads'))['threads'][0]['id'];frame=response(send('stackTrace',{'threadId':tid,'startFrame':0,'levels':8}))['stackFrames'][0]
 ev=response(send('evaluate',{'expression':'&watched_value','frameId':frame['id'],'context':'repl'}));m=re.search(r'0x[0-9a-fA-F]+',ev.get('result',''))
 if not m: raise RuntimeError('Cannot resolve watched_value: '+ev.get('result',''))
 addr=m.group(0);before=response(send('readMemory',{'memoryReference':addr,'count':4}));base64.b64decode(before['data'])
 new=(99).to_bytes(4,sys.byteorder,signed=True);w=response(send('writeMemory',{'memoryReference':addr,'data':base64.b64encode(new).decode(),'allowPartial':False}))
 if w.get('bytesWritten',0)!=4: raise RuntimeError('writeMemory not confirmed: '+repr(w))
 after=response(send('readMemory',{'memoryReference':addr,'count':4}))
 if base64.b64decode(after['data'])!=new: raise RuntimeError('writeMemory readback mismatch')
 info=response(send('dataBreakpointInfo',{'name':addr,'frameId':frame['id'],'bytes':1,'asAddress':True}))
 if not info.get('dataId'): raise RuntimeError('LLDB did not provide dataId for address watchpoint: '+repr(info))
 if 'write' not in info.get('accessTypes',[]): raise RuntimeError('LLDB does not allow write watchpoints here: '+repr(info))
 # Remove the source breakpoint so the next stop must be caused by the data watchpoint.
 response(send('setBreakpoints',{'source':{'path':source},'breakpoints':[],'sourceModified':False}))
 watch=response(send('setDataBreakpoints',{'breakpoints':[{'dataId':info['dataId'],'accessType':'write'}]}))
 points=watch.get('breakpoints',[])
 if len(points)!=1 or not points[0].get('verified'): raise RuntimeError('LLDB did not verify the watchpoint: '+repr(watch))
 response(send('continue',{'threadId':tid}))
 stop=event('stopped',lambda b:'data' in b.get('reason','').lower())
 print('PASS LLDB-DAP: launch, stop, threads, stack, register write/read-back, source breakpoint, memory read/write/read-back, verified data watchpoint stop')
 print('Watchpoint stop reason: '+stop.get('reason','unknown'))
 print(json.dumps(caps,sort_keys=True))
finally:
 try: send('disconnect',{'terminateDebuggee':True,'restart':False})
 except Exception: pass
 try: p.terminate();p.wait(timeout=3)
 except Exception: p.kill()
+regname,'value':regvalue,'frameId':frame['id'],'context':'repl'}))
 if not setreg.get('result'): raise RuntimeError('setExpression did not return a register value: '+repr(setreg))
 reread=response(send('evaluate',{'expression':'
 if not bp.get('breakpoints') or not bp['breakpoints'][0].get('verified'): raise RuntimeError('Breakpoint not verified: '+repr(bp))
 response(send('continue',{'threadId':tid}));event('stopped',lambda b:b.get('reason')=='breakpoint')
 tid=response(send('threads'))['threads'][0]['id'];frame=response(send('stackTrace',{'threadId':tid,'startFrame':0,'levels':8}))['stackFrames'][0]
 ev=response(send('evaluate',{'expression':'&watched_value','frameId':frame['id'],'context':'repl'}));m=re.search(r'0x[0-9a-fA-F]+',ev.get('result',''))
 if not m: raise RuntimeError('Cannot resolve watched_value: '+ev.get('result',''))
 addr=m.group(0);before=response(send('readMemory',{'memoryReference':addr,'count':4}));base64.b64decode(before['data'])
 new=(99).to_bytes(4,sys.byteorder,signed=True);w=response(send('writeMemory',{'memoryReference':addr,'data':base64.b64encode(new).decode(),'allowPartial':False}))
 if w.get('bytesWritten',0)!=4: raise RuntimeError('writeMemory not confirmed: '+repr(w))
 after=response(send('readMemory',{'memoryReference':addr,'count':4}))
 if base64.b64decode(after['data'])!=new: raise RuntimeError('writeMemory readback mismatch')
 print('PASS LLDB-DAP: launch, stop, threads, stack, registers, source breakpoint, read/write memory');print(json.dumps(caps,sort_keys=True))
finally:
 try: send('disconnect',{'terminateDebuggee':True,'restart':False})
 except Exception: pass
 try: p.terminate();p.wait(timeout=3)
 except Exception: p.kill()
+regname,'frameId':frame['id'],'context':'repl'}))
 if reread.get('result','').split()[0].lower()!=regvalue.lower(): raise RuntimeError('Register write read-back mismatch: '+repr((regvalue,reread)))
 bp=response(send('setBreakpoints',{'source':{'path':source},'breakpoints':[{'line':5}],'sourceModified':False}))
 if not bp.get('breakpoints') or not bp['breakpoints'][0].get('verified'): raise RuntimeError('Breakpoint not verified: '+repr(bp))
 response(send('continue',{'threadId':tid}));event('stopped',lambda b:b.get('reason')=='breakpoint')
 tid=response(send('threads'))['threads'][0]['id'];frame=response(send('stackTrace',{'threadId':tid,'startFrame':0,'levels':8}))['stackFrames'][0]
 ev=response(send('evaluate',{'expression':'&watched_value','frameId':frame['id'],'context':'repl'}));m=re.search(r'0x[0-9a-fA-F]+',ev.get('result',''))
 if not m: raise RuntimeError('Cannot resolve watched_value: '+ev.get('result',''))
 addr=m.group(0);before=response(send('readMemory',{'memoryReference':addr,'count':4}));base64.b64decode(before['data'])
 new=(99).to_bytes(4,sys.byteorder,signed=True);w=response(send('writeMemory',{'memoryReference':addr,'data':base64.b64encode(new).decode(),'allowPartial':False}))
 if w.get('bytesWritten',0)!=4: raise RuntimeError('writeMemory not confirmed: '+repr(w))
 after=response(send('readMemory',{'memoryReference':addr,'count':4}))
 if base64.b64decode(after['data'])!=new: raise RuntimeError('writeMemory readback mismatch')
 print('PASS LLDB-DAP: launch, stop, threads, stack, registers, source breakpoint, read/write memory');print(json.dumps(caps,sort_keys=True))
finally:
 try: send('disconnect',{'terminateDebuggee':True,'restart':False})
 except Exception: pass
 try: p.terminate();p.wait(timeout=3)
 except Exception: p.kill()
