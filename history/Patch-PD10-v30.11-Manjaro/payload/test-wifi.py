#!/usr/bin/env python3
# Host-only test: a local datagram mock, no actual Wi-Fi or network mutation.
import socket,threading,subprocess,tempfile,sys
from pathlib import Path
exe=Path(sys.argv[1]).resolve()
subprocess.run([str(exe),'--keyboard-test'],check=True)
print('PASS: real touch keyboard: digits, shift, symbols, delete, max length, clear')
with tempfile.TemporaryDirectory(prefix='pd10-wifi-') as td:
    path=str(Path(td)/'ctrl');s=socket.socket(socket.AF_UNIX,socket.SOCK_DGRAM);s.bind(path);s.settimeout(.1)
    observed=[];monitors=set();state='DISCONNECTED';reject=False;finished=False
    def loop():
        global state
        while not finished:
            try: raw,client=s.recvfrom(16384)
            except TimeoutError:continue
            command=raw.decode('ascii');observed.append(command)
            if command=='STATUS': response=f'wpa_state={state}\n'+('ssid=Home\\x20WiFi\nip_address=192.0.2.10\n' if state=='COMPLETED' else '')
            elif command=='ATTACH':monitors.add(client);response='OK\n'
            elif command=='DETACH':monitors.discard(client);response='OK\n'
            elif command=='SCAN':
                s.sendto(b'OK\n',client)
                for monitor in monitors:s.sendto(b'<3>CTRL-EVENT-SCAN-RESULTS',monitor)
                continue
            elif command=='SCAN_RESULTS':response='bssid / frequency / signal level / flags / ssid\n00:11:22:33:44:55\t2412\t-80\t[WPA2-PSK-CCMP][ESS]\tHome\\x20WiFi\n00:11:22:33:44:56\t2437\t-43\t[WPA2-PSK-CCMP][ESS]\tHome WiFi\n00:11:22:33:44:57\t2462\t-55\t[ESS]\tGuest\n00:11:22:33:44:58\t2412\t-64\t[WPA2-EAP-CCMP][ESS]\tOffice\n00:11:22:33:44:59\t2412\t-5\t[ESS]\t\\x00bad\n'
            elif command=='ADD_NETWORK':response='7\n'
            elif command.startswith('SET_NETWORK 7 psk '):response='FAIL\n' if reject else 'OK\n'
            elif command.startswith('SET_NETWORK 7 '):response='OK\n'
            elif command=='SELECT_NETWORK 7':state='COMPLETED';response='OK\n'
            elif command=='REMOVE_NETWORK 7':response='OK\n'
            elif command=='DISCONNECT':state='DISCONNECTED';response='OK\n'
            else:response='FAIL\n'
            s.sendto(response.encode(),client)
    worker=threading.Thread(target=loop);worker.start()
    def run(op,data='',success=True):
        r=subprocess.run([str(exe),'--wifi-control-test',path,op],input=data,text=True,capture_output=True,timeout=20)
        assert (r.returncode==0)==success,(r.returncode,r.stdout,r.stderr)
        return r.stdout
    try:
        out=run('scan');assert 'COUNT=3' in out and 'Home WiFi|-43|1\nGuest|-55|0\nOffice|-64|2' in out,out
        print('PASS: real UNIX control datagrams, SCAN event, sorted/deduplicated SSIDs and security classification')
        before=len(observed);out=run('connect','Home WiFi\n12"ab\\cd\n');assert 'STATE=CONNECTED OK=1' in out and '12"ab' not in out,out
        assert observed[before:]==['ADD_NETWORK','SET_NETWORK 7 ssid 486f6d652057694669','SET_NETWORK 7 key_mgmt WPA-PSK','SET_NETWORK 7 scan_ssid 1','SET_NETWORK 7 psk "12"ab\\cd"','SELECT_NETWORK 7','STATUS'],observed[before:]
        print('PASS: temporary WPA2 profile, SSID hex, literal password, association and IP status')
        assert 'STATE=DISCONNECTED' in run('disconnect')
        reject=True;before=len(observed);run('connect','Home WiFi\npassword123\n',False);assert 'REMOVE_NETWORK 7' in observed[before:] and 'SELECT_NETWORK 7' not in observed[before:]
        before=len(observed);run('connect','Home WiFi\nshort\n',False);assert observed[before:]==['STATUS']
        assert not any('SAVE_CONFIG' in x for x in observed)
        print('PASS: disconnect, rejected password rollback, no persistent config writes')
    finally:finished=True;worker.join();s.close()
