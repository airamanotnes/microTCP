"""Loopback UDP proxy injects reproducible packet loss, corruption and reordering."""
import pathlib, socket, struct, subprocess, sys, tempfile, threading, time, zlib

BIN = sys.argv[1]

def run_case(case):
    with tempfile.TemporaryDirectory() as td:
        src, dst = pathlib.Path(td)/'source.bin', pathlib.Path(td)/'target.bin'
        src.write_bytes(bytes((i*37+11)%256 for i in range(49157)))
        with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as reserve:
            reserve.bind(('127.0.0.1', 0)); server_addr=reserve.getsockname()
        proxy=socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        proxy.bind(('127.0.0.1',0)); proxy.settimeout(.05)
        port=proxy.getsockname()[1]; stop=threading.Event(); injected=[]; client_addr=None
        held=None; data_seen=0; fin_seen=set()
        def forward():
            nonlocal client_addr, held, data_seen
            while not stop.is_set():
                try: packet, addr=proxy.recvfrom(65536)
                except socket.timeout: continue
                if addr==server_addr:
                    if client_addr is None: continue
                    dest=client_addr; direction='s'
                else:
                    client_addr=addr; dest=server_addr; direction='c'
                if len(packet)<32: continue
                seq, ack, flags, win, size=struct.unpack_from('!IIHHI',packet)
                if direction=='c' and size: data_seen+=1
                if case=='handshake' and direction=='c' and flags==2 and 'syn' not in injected:
                    injected.append('syn'); continue
                if case=='handshake' and direction=='s' and flags==10 and 'synack' not in injected:
                    injected.append('synack'); continue
                if case=='handshake' and direction=='c' and flags==8 and not size and 'third_ack' not in injected:
                    injected.append('third_ack'); continue
                if case=='data' and direction=='c' and size and 'drop' not in injected:
                    injected.append('drop'); continue
                if case=='data' and direction=='c' and size and data_seen>=4 and 'corrupt' not in injected:
                    injected.append('corrupt'); packet=packet[:-1]+bytes([packet[-1]^0xff])
                if case=='data' and direction=='c' and size and data_seen>=7 and 'reorder' not in injected:
                    if held is None: held=packet; continue
                    proxy.sendto(packet,dest); proxy.sendto(held,dest); held=None; injected.append('reorder'); continue
                if case=='ack' and direction=='s' and flags==8 and not size and len(injected)<5:
                    injected.append('ack'); continue
                if case=='zero' and direction=='s' and flags==8 and not size and data_seen and 'probe' not in injected:
                    if 'zero' not in injected: injected.append('zero')
                    # Force a zero advertised window until a real window probe arrives.
                    packet=bytearray(packet); struct.pack_into('!H',packet,10,0); struct.pack_into('!I',packet,28,0)
                    struct.pack_into('!I',packet,28,zlib.crc32(packet)); packet=bytes(packet)
                if case=='zero' and direction=='c' and flags==24 and 'probe' not in injected:
                    injected.append('probe')
                if case=='fin_ack':
                    if flags==9: fin_seen.add(direction)
                    if flags==8 and not size and len(fin_seen)==2 and not injected:
                        injected.append('final_ack'); continue
                if case=='fin' and flags==9 and direction not in injected:
                    injected.append(direction); continue
                proxy.sendto(packet,dest)
        thread=threading.Thread(target=forward,daemon=True); thread.start()
        server=subprocess.Popen([BIN,'-s','-m','-p',str(server_addr[1]),'-f',str(dst)], stdout=subprocess.PIPE, stderr=subprocess.PIPE)
        client=None
        try:
            time.sleep(.08)
            client=subprocess.Popen([BIN,'-m','-p',str(port),'-a','127.0.0.1','-f',str(src)],stdout=subprocess.PIPE,stderr=subprocess.PIPE)
            co,ce=client.communicate(timeout=15); so,se=server.communicate(timeout=15)
            assert client.returncode==server.returncode==0,(case,co,ce,so,se,injected)
            assert src.read_bytes()==dst.read_bytes(),case
            expected={'handshake':3,'data':3,'ack':5,'fin':2,'zero':2,'fin_ack':1}[case]
            assert len(injected)==expected,(case,injected)
            print(f'PASS {case}: {injected}; 49157 bytes identical',flush=True)
        finally:
            for proc in (client,server):
                if proc is not None and proc.poll() is None: proc.kill(); proc.wait()
            stop.set(); thread.join(); proxy.close()

for case in ('handshake','data','ack','fin','zero','fin_ack'): run_case(case)
