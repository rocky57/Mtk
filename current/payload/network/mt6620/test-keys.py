#!/usr/bin/env python3
"""Exercise the real pinned MT6620 key callbacks at their OID boundary.

This verifies command selection and payload validation, not RF, encryption,
firmware execution, kernel ABI layout or association on a physical device.
"""
import os
from pathlib import Path
import resource
import shlex
import subprocess
import sys
import tempfile

sys.dont_write_bytecode = True
from port import port_key_callbacks, port_key_capabilities

P = Path(__file__).resolve().parent
fixture = (P/'fixtures/key-vendor.c').read_text()
capabilities = '''static const UINT_32 mtk_cipher_suites[] = {
/* keep WEP first, it may be removed below */
\tWLAN_CIPHER_SUITE_WEP40,
\tWLAN_CIPHER_SUITE_WEP104,
\tWLAN_CIPHER_SUITE_TKIP,
\tWLAN_CIPHER_SUITE_CCMP,

/* keep last -- depends on hw flags! */
\tWLAN_CIPHER_SUITE_AES_CMAC
};'''
support = r'''
#include <assert.h>
#include <errno.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
typedef uint8_t u8, UINT_8;
typedef uint32_t UINT_32;
typedef int INT_32, WLAN_STATUS;
typedef struct { int unused; } GLUE_INFO_T, *P_GLUE_INFO_T;
struct wiphy { GLUE_INFO_T *priv; };
struct net_device { int unused; };
struct key_params { const u8 *key; int key_len; UINT_32 cipher; };
typedef struct { UINT_32 u4Length, u4KeyIndex, u4KeyLength;
 u8 arBSSID[6]; uint64_t rKeyRSC; u8 aucKeyMaterial[32]; } PARAM_KEY_T;
typedef struct { UINT_32 u4Length, u4KeyIndex; u8 arBSSID[6]; } PARAM_REMOVE_KEY_T;
#define WLAN_CIPHER_SUITE_WEP40 0x000fac01
#define WLAN_CIPHER_SUITE_TKIP 0x000fac02
#define WLAN_CIPHER_SUITE_CCMP 0x000fac04
#define WLAN_CIPHER_SUITE_WEP104 0x000fac05
#define WLAN_CIPHER_SUITE_AES_CMAC 0x000fac06
#define WLAN_STATUS_SUCCESS 0
#define FALSE false
#define TRUE true
#define BIT(n) (1U << (n))
#define ASSERT assert
#define DBGLOG(...) ((void)0)
#define printk printf
#define kalMemZero(p,n) memset(p,0,n)
#define kalMemCopy memcpy
#define COPY_MAC_ADDR(d,s) memcpy(d,s,6)
enum { wlanoidSetAddKey, wlanoidSetRemoveKey };
static GLUE_INFO_T *wiphy_priv(struct wiphy *w) { return w->priv; }
static bool is_valid_ether_addr(const u8 *p) {
 static const u8 zero[6]={0}; return !(p[0]&1) && memcmp(p,zero,6);
}
static bool is_broadcast_ether_addr(const u8 *p) {
 static const u8 all[6]={255,255,255,255,255,255}; return !memcmp(p,all,6);
}
static void eth_broadcast_addr(u8 *p) { memset(p,255,6); }
static int calls, failed_oid, last_op;
static PARAM_KEY_T last_add;
static PARAM_REMOVE_KEY_T last_remove;
static WLAN_STATUS kalIoctl(P_GLUE_INFO_T g,int op,const void *data,UINT_32 n,
 bool a,bool b,bool c,bool d,UINT_32 *result) {
 (void)g;(void)result;assert(!a&&!b&&c&&!d);calls++;last_op=op;
 if(op==wlanoidSetAddKey){memset(&last_add,0,sizeof last_add);assert(n<=sizeof last_add);memcpy(&last_add,data,n);}
 else {assert(op==wlanoidSetRemoveKey);assert(n==sizeof last_remove);memcpy(&last_remove,data,n);}
 return failed_oid ? 1 : WLAN_STATUS_SUCCESS;
}
'''
tests = r'''
static GLUE_INFO_T glue;
static struct wiphy wiphy={.priv=&glue};
static struct net_device netdev;
static u8 key[32], original[32];
static const u8 peer[6]={2,3,4,5,6,7}, zero[6]={0}, group[6]={255,255,255,255,255,255};
static struct key_params params;
static void reset_test(void) {
 calls=failed_oid=0;last_op=-1;memset(&last_add,0,sizeof last_add);memset(&last_remove,0,sizeof last_remove);
 for(unsigned i=0;i<sizeof key;i++)key[i]=(u8)i;
 memcpy(original,key,sizeof key);params=(struct key_params){.key=key,.key_len=16,.cipher=WLAN_CIPHER_SUITE_CCMP};
}
static int add(u8 index,bool pairwise,const u8 *mac) {
 return mtk_cfg80211_add_key(&wiphy,&netdev,index,pairwise,mac,&params);
}
static int remove_key(u8 index,bool pairwise,const u8 *mac) {
 return mtk_cfg80211_del_key(&wiphy,&netdev,index,pairwise,mac);
}
static void test_caps(void) {
 assert(sizeof mtk_cipher_suites/sizeof mtk_cipher_suites[0]==2);
 assert(mtk_cipher_suites[0]==WLAN_CIPHER_SUITE_TKIP);
 assert(mtk_cipher_suites[1]==WLAN_CIPHER_SUITE_CCMP);
 /* The Linux 5.19 wiphy_new_nm warning predicate. */
 assert(!(callbacks.add_key&&(!callbacks.del_key||!callbacks.set_default_key)));
 for(unsigned i=0;i<4;i++) {
  assert(callbacks.set_default_key(&wiphy,&netdev,i,true,true)==-EOPNOTSUPP);
  assert(calls==0);
 }
}
static void test_del(void) {
 reset_test();assert(remove_key(0,true,peer)==0);assert(calls==1);assert(last_op==wlanoidSetRemoveKey);
 assert(last_remove.u4KeyIndex==BIT(30));assert(!memcmp(last_remove.arBSSID,peer,6));
 reset_test();assert(remove_key(2,false,NULL)==0);assert(calls==1);
 assert(last_remove.u4KeyIndex==2);assert(is_broadcast_ether_addr(last_remove.arBSSID));
 reset_test();failed_oid=1;assert(remove_key(0,true,peer)<0);assert(calls==1);
 reset_test();assert(remove_key(4,false,NULL)==-EINVAL);assert(calls==0);
 assert(remove_key(1,true,peer)==-EINVAL);assert(calls==0);
 assert(remove_key(0,true,group)==-EINVAL);assert(calls==0);
 assert(remove_key(0,true,NULL)==-EINVAL);assert(calls==0);
 assert(remove_key(0,false,peer)==-EOPNOTSUPP);assert(calls==0);
}
static void test_add(void) {
 reset_test();assert(add(0,true,peer)==0);assert(calls==1);assert(last_op==wlanoidSetAddKey);
 assert(last_add.u4KeyIndex==(BIT(30)|BIT(31)));assert(!memcmp(last_add.arBSSID,peer,6));
 assert(last_add.u4Length==offsetof(PARAM_KEY_T,aucKeyMaterial)+16);
 assert(!memcmp(last_add.aucKeyMaterial,original,16));assert(!memcmp(key,original,sizeof key));
 reset_test();assert(add(1,false,NULL)==0);assert(last_add.u4KeyIndex==1);
 assert(is_broadcast_ether_addr(last_add.arBSSID));assert(!memcmp(last_add.aucKeyMaterial,key,16));
 reset_test();params.cipher=WLAN_CIPHER_SUITE_TKIP;params.key_len=32;
 assert(add(0,true,peer)==0);assert(calls==1);
 assert(!memcmp(last_add.aucKeyMaterial,key,16));
 assert(!memcmp(last_add.aucKeyMaterial+16,key+24,8));
 assert(!memcmp(last_add.aucKeyMaterial+24,key+16,8));assert(!memcmp(key,original,sizeof key));
 reset_test();failed_oid=1;assert(add(0,true,peer)<0);assert(calls==1);
 reset_test();for(int i=0;i<=33;i++)if(i!=16){params.key_len=i;assert(add(0,true,peer)==-EINVAL);assert(calls==0);}
 reset_test();params.key=NULL;assert(add(0,true,peer)==-EINVAL);assert(calls==0);
 reset_test();assert(mtk_cfg80211_add_key(&wiphy,&netdev,0,true,peer,NULL)==-EINVAL);assert(calls==0);
 assert(add(4,false,NULL)==-EINVAL);assert(calls==0);
 assert(add(1,true,peer)==-EINVAL);assert(calls==0);
 assert(add(0,true,NULL)==-EINVAL);assert(calls==0);
 assert(add(0,true,zero)==-EINVAL);assert(calls==0);
 assert(add(0,true,group)==-EINVAL);assert(calls==0);
 assert(add(0,false,peer)==-EOPNOTSUPP);assert(calls==0);
}
static void test_unsupported(void) {
 static const UINT_32 ciphers[]={WLAN_CIPHER_SUITE_WEP40,WLAN_CIPHER_SUITE_WEP104,WLAN_CIPHER_SUITE_AES_CMAC,0xdeadbeef};
 for(unsigned i=0;i<sizeof ciphers/sizeof ciphers[0];i++){
  reset_test();params.cipher=ciphers[i];params.key_len=i==0?5:13;
  assert(add(0,false,NULL)==-EOPNOTSUPP);assert(calls==0);assert(!memcmp(key,original,sizeof key));
 }
}
int main(int argc,char **argv) {
 assert(argc==2);reset_test();
 if(!strcmp(argv[1],"caps"))test_caps();
 else if(!strcmp(argv[1],"add"))test_add();
 else if(!strcmp(argv[1],"del"))test_del();
 else if(!strcmp(argv[1],"unsupported"))test_unsupported();
 else return 99;
 puts("PASS: real MT6620 key callback case");return 0;
}
'''
ops = r'''
struct ops {
 int (*add_key)(struct wiphy *,struct net_device *,u8,bool,const u8 *,struct key_params *);
 int (*del_key)(struct wiphy *,struct net_device *,u8,bool,const u8 *);
 int (*set_default_key)(struct wiphy *,struct net_device *,u8,bool,bool);
};
static const struct ops callbacks={
 .add_key=mtk_cfg80211_add_key,
 .del_key=mtk_cfg80211_del_key,
 .set_default_key=mtk_cfg80211_set_default_key,
};
'''

with tempfile.TemporaryDirectory(prefix='pd10-key-callback-') as name:
    root = Path(name)
    src, binary = root/'keys.c', root/'keys'
    compiler = shlex.split(os.environ.get('HOSTCC', os.environ.get('CC', 'cc')))
    flags = ['-std=c11', '-O2', '-Wall', '-Wextra', '-Werror',
             '-Wno-unused-parameter', '-Wno-unused-function']
    src.write_text(support+port_key_callbacks(fixture)+port_key_capabilities(capabilities+ops)+tests)
    subprocess.run(compiler+flags+[str(src), '-o', str(binary)], check=True)
    for case in ('caps', 'add', 'del', 'unsupported'):
        subprocess.run([str(binary), case], check=True)

    # The same boundary tests must reject the delivered r2 implementation.
    old = fixture.replace('((UINT_32) & (((P_P2P_PARAM_KEY_T) 0)->aucKeyMaterial))',
                          'offsetof(PARAM_KEY_T, aucKeyMaterial)')
    old = old.replace('\tif (params->key) {', '\tif (!params->key || params->key_len <= 0 || params->key_len > (int)sizeof(rKey.aucKeyMaterial) || key_index > 3) return -EINVAL;\n\tif (params->key) {')
    oldops = ops.replace('.set_default_key=mtk_cfg80211_set_default_key,', '.set_default_key=NULL,')
    src.write_text(support+old+capabilities+oldops+tests)
    subprocess.run(compiler+flags+[str(src), '-o', str(binary)], check=True)
    for case in ('caps', 'del', 'unsupported'):
        result = subprocess.run([str(binary), case], capture_output=True, text=True,
                                preexec_fn=lambda: resource.setrlimit(resource.RLIMIT_CORE, (0, 0)))
        if result.returncode == 0:
            raise SystemExit('Regression fixture accepted old broken '+case+' implementation')
        print('PASS: old r2 key implementation rejected by '+case+' regression')
for name in ('add_key', 'del_key', 'set_default_key'):
    broken = ops.replace('.'+name+'=mtk_cfg80211_'+name+',', '.'+name+'=NULL,')
    try:
        port_key_capabilities(capabilities+broken)
    except SystemExit as error:
        assert 'required cfg80211 key callback missing: '+name in str(error)
    else:
        raise SystemExit('Missing production callback was accepted: '+name)
print('PASS: STA capabilities, PTK/GTK add/delete flags, TKIP MIC order, input '
      'validation and OID errors; no firmware/RF association claim')
