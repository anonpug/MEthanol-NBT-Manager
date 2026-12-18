# SPDX-License-Identifier: MPL-2.0
"""Linux synthetic integration, no remote connection. inotify sees every CDS open."""
import ctypes, fcntl, os, select, signal, socket, struct, subprocess, sys, tempfile, time
from pathlib import Path
from contextlib import contextmanager
NAMES=('driving.gear','driving.speedActual')
HEADER=struct.Struct('iIII')
class Monitor:
    def __init__(self,root):
        c=ctypes.CDLL(None,use_errno=True)
        self.fd=c.inotify_init1(os.O_NONBLOCK|os.O_CLOEXEC)
        assert self.fd>=0
        # Directory-wide watch: also detect writes outside our two fixture files.
        assert c.inotify_add_watch(self.fd,os.fsencode(root),0x20|0x8|0x100|0x200) >= 0
    def events(self):
        result=[]
        while True:
            try: raw=os.read(self.fd,16384)
            except BlockingIOError: break
            cur=0
            while cur<len(raw):
                _,mask,_,size=HEADER.unpack_from(raw,cur); cur+=HEADER.size
                name=raw[cur:cur+size].split(b'\0')[0].decode(); cur+=size
                result.append((name,mask))
        return result
    def close(self): os.close(self.fd)
@contextmanager
def launch(binary,root,mode):
    knobs,controller=socket.socketpair(socket.AF_UNIX,socket.SOCK_DGRAM)
    rd,wr=os.pipe()
    env={k:v for k,v in os.environ.items() if not k.startswith('NBT_')}
    env.update(NBT_LAUNCH=mode,NBT_SURFACE='1291',NBT_CONTROLLER_FD=str(controller.fileno()),
             NBT_BRIDGE_CAPS='show,controller,runner,car-data',NBT_CDS_DIR=str(root),LIBGL_ALWAYS_SOFTWARE='1')
    with knobs,controller,tempfile.TemporaryFile() as lease,tempfile.TemporaryFile() as log:
        p=subprocess.Popen([binary,'--ready-fd',str(wr),'--lease-fd',str(lease.fileno())],
            pass_fds=(controller.fileno(),wr,lease.fileno()),env=env,stdout=log,stderr=log)
        os.close(wr)
        try:
            assert select.select([rd],[],[],5)[0] and os.read(rd,1)==b'R', 'missing READY'
            def send(i,keys=0): knobs.send(struct.pack('<BBBBIIi',0x43,1,1,0,i,keys,0))
            def back():
                send(50,4);time.sleep(.09);assert p.poll() is None
                send(51);assert p.wait(timeout=3)==0,'short BACK failed'
            def heartbeat():
                assert select.select([rd],[],[],3)[0] and os.read(rd,1)==b'R','no heartbeat'
            yield p,send,back,heartbeat
            fcntl.lockf(lease,fcntl.LOCK_EX|fcntl.LOCK_NB)
        except BaseException as exc:
            print(os.pread(log.fileno(),2048,0).decode(errors='replace'),file=sys.stderr)
            raise exc
        finally:
            if p.poll() is None: p.kill();p.wait()
            os.close(rd)
def run(binary):
    with tempfile.TemporaryDirectory() as tmp:
        root=Path(tmp)
        for name,key,num in zip(NAMES,('gear','speedActual'),(4,0)):
            (root/('nbt-bridge1-cds-'+name)).write_text('1 {"%s":%d}\n'%(key,num))
        mon=Monitor(root)
        try:
            with launch(binary,root,'check') as (proc,send,back,beat):
                # No user mode, even with permitted-looking location and input.
                proc.send_signal(signal.SIGUSR1); beat()
                assert mon.events()==[], 'health mode read CDS'
                proc.terminate(); assert proc.wait(3)==0
            with launch(binary,root,'user') as (proc,send,back,beat):
                send(1); time.sleep(.15); assert mon.events()==[], 'read before consent'
                back()
                assert mon.events()==[], 'BACK observed data'
            with launch(binary,root,'user') as (proc,send,back,beat):
                send(1); time.sleep(.10); send(2,1); time.sleep(.09); send(3)
                # Drain often enough to distinguish successive opens.
                all_events=[]
                for _ in range(24):
                    time.sleep(.5); all_events+=mon.events()
                expected={'nbt-bridge1-cds-'+n for n in NAMES}
                assert {n for n,_ in all_events}==expected,all_events
                assert all(mask==0x20 for _,mask in all_events),'unexpected writes'
                counts={n:sum(1 for s,_ in all_events if s==n) for n in expected}
                assert all(v==10 for v in counts.values()),counts
                send(4,1); time.sleep(.1); send(5); time.sleep(1.1)
                assert mon.events()==[], 'snapshot reopened data'
                back()
        finally: mon.close()
    print('lifecycle: READY/heartbeat, zero health & idle reads; 10 reads per stream, no CDS writes; short BACK/lease release passed')
if __name__=='__main__': run(str(Path(sys.argv[1]).resolve()))
