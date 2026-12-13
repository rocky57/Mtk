#!/usr/bin/env python3
"""Compile the real pinned connect callback against an OID boundary model."""
from pathlib import Path
import os
import resource
import shlex
import subprocess
import sys
import tempfile
sys.dont_write_bytecode = True
from port import port_connect_lifecycle

P=Path(__file__).resolve().parent
fixture=(P/'fixtures/connect-vendor.c').read_text()
support=(P/'fixtures/connect-harness.h').read_text()
# Existing, unrelated compatibility fixes that precede the new transform.
fixture=fixture.replace('sizeof(MAC_ADDR_LEN),','MAC_ADDR_LEN,').replace(
    'kalMemSet(prWepKey, 0, sizeof(prWepKey));','kalMemSet(prWepKey, 0, sizeof(wepBuf));')
tests=r'''
static struct adapter adapter;
static GLUE_INFO_T glue;
static struct wiphy wiphy={.priv=&glue};
static struct net_device netdev;
static const UINT_8 ssid[]="unit-test";
static struct cfg80211_connect_params sme;
static void reset_test(void){
 memset(&adapter,0,sizeof adapter);memset(&glue,0,sizeof glue);memset(&sme,0,sizeof sme);
 glue.prAdapter=&adapter;glue.pd10_link_state=PD10_IDLE;
 sme.ssid=ssid;sme.ssid_len=sizeof(ssid)-1;sme.auth_type=NL80211_AUTHTYPE_OPEN_SYSTEM;
 sme.privacy=true;sme.crypto.wpa_versions=NL80211_WPA_VERSION_2;
 sme.crypto.n_ciphers_pairwise=1;sme.crypto.ciphers_pairwise[0]=WLAN_CIPHER_SUITE_CCMP;
 sme.crypto.cipher_group=WLAN_CIPHER_SUITE_CCMP;sme.crypto.n_akm_suites=1;sme.crypto.akm_suites[0]=WLAN_AKM_SUITE_PSK;
 calls=0;failed_op=-1;last_auth=-1;last_join=-1;complete_now=0;
}
static int connect_call(void){return mtk_cfg80211_connect(&wiphy,&netdev,&sme);}
int main(int argc,char **argv){
 (void)argv;assert(argc==1);
 reset_test();glue.pd10_link_state=PD10_CONNECTED;
 assert(connect_call()==-EBUSY);assert(calls==0);assert(glue.pd10_link_state==PD10_CONNECTED);
 reset_test();glue.pd10_link_state=PD10_CONNECTING;
 assert(connect_call()==-EBUSY);assert(calls==0);assert(glue.pd10_link_state==PD10_CONNECTING);
 for(int i=0;i<4;i++){
  static const int ops[]={wlanoidSetInfrastructureMode,wlanoidSetAuthMode,wlanoidSetEncryptionStatus,wlanoidSetSsid};
  reset_test();failed_op=ops[i];assert(connect_call()<0);assert(glue.pd10_link_state==PD10_IDLE);
  assert(calls==i+1);failed_op=-1;assert(connect_call()==0);assert(glue.pd10_link_state==PD10_CONNECTING);
 }
 reset_test();sme.crypto.ciphers_pairwise[0]=0xdeadbeef;
 assert(connect_call()==-EOPNOTSUPP);assert(calls==0);assert(glue.pd10_link_state==PD10_IDLE);
 for(int i=0;i<3;i++){
  static const unsigned int unsupported[]={WLAN_CIPHER_SUITE_WEP40,WLAN_CIPHER_SUITE_WEP104,WLAN_CIPHER_SUITE_AES_CMAC};
  reset_test();sme.crypto.ciphers_pairwise[0]=unsupported[i];
  assert(connect_call()==-EOPNOTSUPP);assert(calls==0);assert(glue.pd10_link_state==PD10_IDLE);
  reset_test();sme.crypto.cipher_group=unsupported[i];
  assert(connect_call()==-EOPNOTSUPP);assert(calls==0);
 }
 reset_test();sme.auth_type=NL80211_AUTHTYPE_SHARED_KEY;
 assert(connect_call()==-EOPNOTSUPP);assert(calls==0);
 reset_test();sme.key=ssid;sme.key_len=5;
 assert(connect_call()==-EOPNOTSUPP);assert(calls==0);
 reset_test();sme.crypto.n_ciphers_pairwise=0;
 assert(connect_call()==-EOPNOTSUPP);assert(calls==0);
 reset_test();sme.crypto.wpa_versions=0;sme.crypto.n_ciphers_pairwise=0;
 sme.crypto.cipher_group=0;sme.crypto.n_akm_suites=0;sme.privacy=false;
 assert(connect_call()==0);assert(calls==4);assert(last_auth==AUTH_MODE_OPEN);
 reset_test();sme.crypto.wpa_versions=NL80211_WPA_VERSION_1|NL80211_WPA_VERSION_2;
 assert(connect_call()==0);assert(last_auth==AUTH_MODE_WPA2_PSK);
 reset_test();sme.mfp=NL80211_MFP_REQUIRED;
 assert(connect_call()==-EOPNOTSUPP);assert(calls==0);assert(glue.pd10_link_state==PD10_IDLE);
 reset_test();sme.ssid_len=33;assert(connect_call()==-EINVAL);assert(calls==0);
 reset_test();sme.crypto.n_akm_suites=0;assert(connect_call()==-EINVAL);assert(calls==0);
 static const UINT_8 selected_bssid[]={2,3,4,5,6,7};
 reset_test();sme.bssid=selected_bssid;assert(connect_call()==0);assert(calls==4);
 assert(last_join==wlanoidSetSsid);assert(last_join_ssid.u4SsidLen==sizeof ssid-1);
 assert(!memcmp(last_join_ssid.aucSsid,ssid,sizeof ssid-1));
 assert(adapter.rWifiVar.rConnSettings.fgIsConnByBssidIssued);
 assert(!memcmp(adapter.rWifiVar.rConnSettings.aucBSSID,selected_bssid,6));
 glue.pd10_link_state=PD10_IDLE;sme.bssid=NULL;assert(connect_call()==0);
 assert(!adapter.rWifiVar.rConnSettings.fgIsConnByBssidIssued);
 reset_test();sme.bssid=selected_bssid;sme.ssid_len=0;assert(connect_call()==0);
 assert(last_join==wlanoidSetBssid);assert(calls==4);
 reset_test();complete_now=1;assert(connect_call()==0);assert(glue.pd10_link_state==PD10_CONNECTED);
 puts("PASS: real vendor connect callback preserves live link, propagates OID errors, releases failed attempt, prefers WPA2, preserves SSID+BSSID, handles immediate completion");
 return 0;
}
'''
with tempfile.TemporaryDirectory() as td:
    src=Path(td)/'connect.c';exe=Path(td)/'connect'
    src.write_text(support+port_connect_lifecycle(fixture)+tests)
    compiler=shlex.split(os.environ.get('HOSTCC',os.environ.get('CC','cc')))
    subprocess.run(compiler+['-std=c11','-O2','-Wall','-Wextra','-Werror','-Wno-unused-parameter',
                    '-Wno-unused-variable',str(src),'-o',str(exe)],check=True)
    subprocess.run([str(exe)],check=True)
    # Reproduce the delivered pre-fix ordering against the SAME test boundary:
    # it clears firmware key/auth state before returning EBUSY.
    old=fixture.replace('\tif (sme->ssid_len > 0) {',
         '\tif (atomic_cmpxchg(&prGlueInfo->pd10_link_state,PD10_IDLE,PD10_CONNECTING)!=PD10_IDLE)return -EBUSY;\n\tif (sme->ssid_len > 0) {')
    src.write_text(support+old+tests)
    subprocess.run(compiler+['-std=c11','-O2',str(src),'-o',str(exe)],check=True)
    baseline=subprocess.run([str(exe)],capture_output=True,text=True,
                            preexec_fn=lambda: resource.setrlimit(resource.RLIMIT_CORE,(0,0)))
    assert baseline.returncode!=0 and 'calls==0' in baseline.stderr,baseline
    print('PASS: regression test rejects the old late-EBUSY implementation')
