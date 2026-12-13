/* SPDX-License-Identifier: GPL-2.0-only
 * Host model of the cfg80211/OID boundary, for the pinned real callback.
 * It tests driver control flow, not RF, encryption, or Linux ABI layout.
 */
#include <assert.h>
#include <errno.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <linux/nl80211.h>
#include <linux/wireless.h>
typedef unsigned int UINT_32;
typedef unsigned char UINT_8,*PUINT_8;
typedef unsigned long WLAN_STATUS;
typedef void *PVOID;
typedef bool BOOLEAN;
typedef int ENUM_PARAM_ENCRYPTION_STATUS_T,ENUM_PARAM_AUTH_MODE_T,ENUM_PARAM_OP_MODE_T;
enum { AUTH_MODE_OPEN, AUTH_MODE_AUTO_SWITCH, AUTH_MODE_WPA, AUTH_MODE_WPA_PSK,
       AUTH_MODE_WPA2, AUTH_MODE_WPA2_PSK };
enum { ENUM_ENCRYPTION_DISABLED, ENUM_ENCRYPTION1_ENABLED,
       ENUM_ENCRYPTION2_ENABLED, ENUM_ENCRYPTION3_ENABLED };
enum { wlanoidSetInfrastructureMode,wlanoidSetAuthMode,wlanoidSetEncryptionStatus,
       wlanoidSetAddWep,wlanoidSetSsid,wlanoidSetBssid };
#define WLAN_STATUS_SUCCESS 0
#define WLAN_CIPHER_SUITE_WEP40 0x000fac01
#define WLAN_CIPHER_SUITE_TKIP 0x000fac02
#define WLAN_CIPHER_SUITE_CCMP 0x000fac04
#define WLAN_CIPHER_SUITE_WEP104 0x000fac05
#define WLAN_CIPHER_SUITE_AES_CMAC 0x000fac06
#define WLAN_AKM_SUITE_8021X 0x000fac01
#define WLAN_AKM_SUITE_PSK 0x000fac02
#define NET_TYPE_AUTO_SWITCH 2
#define PD10_IDLE 0
#define PD10_CONNECTING 1
#define PD10_CONNECTED 2
#define TRUE true
#define FALSE false
#define BIT(n) (1U<<(n))
#define MAC_ADDR_LEN 6
#define ASSERT assert
#define DBGLOG(...) ((void)0)
#define kalMemSet memset
#define kalMemZero(p,n) memset(p,0,n)
#define kalMemCopy memcpy
#define COPY_MAC_ADDR(d,s) memcpy((d),(s),MAC_ADDR_LEN)
#define COPY_SSID(d,n,s,l) do{(n)=(l);memcpy((d),(s),(l));}while(0)
typedef struct {UINT_32 u4SsidLen;UINT_8 aucSsid[32];} PARAM_SSID_T;
typedef struct {UINT_32 u4Length,u4KeyIndex,u4KeyLength;UINT_8 aucKeyMaterial[32];} PARAM_WEP_T,*P_PARAM_WEP_T;
static UINT_8 wepBuf[64];
struct adapter {struct {struct {int eOPMode;
 bool fgIsConnByBssidIssued;UINT_8 aucBSSID[6];struct {
 UINT_32 au4PairwiseKeyCipherSuite[1],u4GroupKeyCipherSuite,au4AuthKeyMgtSuite[1];
} rRsnInfo;} rConnSettings;} rWifiVar;};
typedef struct {
 struct adapter *prAdapter;
 struct {UINT_32 u4WpaVersion,u4KeyMgmt,u4CipherGroup,u4CipherPairwise,u4AuthAlg;bool fgPrivacyInvoke;}rWpaInfo;
 bool fgWpsActive,pd10_local_disconnect;
 UINT_8 aucWSCAssocInfoIE[200];unsigned int u2WSCAssocInfoIELen;
 int pd10_link_state;
} GLUE_INFO_T,*P_GLUE_INFO_T;
struct wiphy {GLUE_INFO_T *priv;};
struct net_device {int unused;};
struct cfg80211_connect_params {
 const UINT_8 *ssid,*bssid,*ie,*key;
 unsigned int ssid_len,ie_len,key_len,key_idx,auth_type,mfp;
 bool privacy;
 struct {unsigned int wpa_versions,n_ciphers_pairwise,ciphers_pairwise[2],cipher_group,n_akm_suites,akm_suites[2];}crypto;
};
static GLUE_INFO_T *wiphy_priv(struct wiphy *w){return w->priv;}
static int atomic_cmpxchg(int *p,int expected,int desired){int v=*p;if(v==expected)*p=desired;return v;}
static bool is_valid_ether_addr(const UINT_8 *p){static const UINT_8 z[6]={0};return !(p[0]&1)&&memcmp(p,z,6);}
static int calls,failed_op=-1,last_auth,last_join,complete_now;
static PARAM_SSID_T last_join_ssid;
static WLAN_STATUS kalIoctl(P_GLUE_INFO_T g,int op,const void *data,size_t size,int a,int b,int c,int d,UINT_32 *len)
{
 (void)size;(void)a;(void)b;(void)c;(void)d;(void)len;calls++;
 if(op==wlanoidSetAuthMode)last_auth=*(const int *)data;
 if(op==failed_op)return 1;
 if(op==wlanoidSetSsid){assert(size==sizeof last_join_ssid);last_join=op;memcpy(&last_join_ssid,data,size);}
 if(op==wlanoidSetBssid){assert(size==MAC_ADDR_LEN);last_join=op;}
 if(op==wlanoidSetSsid&&complete_now)atomic_cmpxchg(&g->pd10_link_state,PD10_CONNECTING,PD10_CONNECTED);
 return WLAN_STATUS_SUCCESS;
}
