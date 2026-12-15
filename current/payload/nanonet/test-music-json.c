/* SPDX-License-Identifier: GPL-2.0-only */
/* Regression cases for actual metadata from the API, not a second parser. */
#define NANO_LIBRARY
#include "nano-net.c"
static unsigned failures;
#define CHECK(condition) do { if(!(condition)){fprintf(stderr,"FAIL music JSON line %d: %s\n",__LINE__,#condition);failures++;} } while(0)
int main(void){
 struct mj_view root,value;char out[256],json[2048],id[300];
 memset(id,'a',sizeof id-1);id[sizeof id-1]=0;
 snprintf(json,sizeof json,"{\"id\":\"%s\",\"name\":\"short\"}",id);
 CHECK(mj_document(json,strlen(json),&root));
 CHECK(mj_get_text(root,"id",out,129)==2); /* truncation must not become true=1 */
 CHECK(strlen(out)==128);CHECK(mj_get_text(root,"name",out,sizeof out)==1&&!strcmp(out,"short"));
 const char *names[]={"{\"name\":\"a\\u0085b\"}",("{\"name\":\"a\xc2\x85" "b\"}"),"{\"name\":\"a\\u0000b\"}"};
 for(size_t i=0;i<sizeof names/sizeof *names;i++){
  CHECK(mj_document(names[i],strlen(names[i]),&root));
  CHECK(mj_get_text(root,"name",out,sizeof out)==1&&!strcmp(out,"a b"));
  CHECK(music_text_ok(out,sizeof out));
 }
 const char *track="{\"album\":{\"name\":\"wrong\",\"uri\":\"spotify:album:wrong\"},\"name\":\"\\u0141\\u00f3d\\u017a \\ud83c\\udfb5\",\"uri\":\"spotify:track:right\",\"type\":\"track\"}";
 CHECK(mj_document(track,strlen(track),&root));
 struct music_item item;CHECK(music_json_item(root,"track",&item));
 CHECK(!strcmp(item.key,"spotify:track:right"));CHECK(!strcmp(item.title,"Łódź 🎵"));
 CHECK(mj_get_text(root,"name",out,8)==2);CHECK(music_text_ok(out,8));
 const char *invalid[]={"{\"items\":[1,]}","{\"items\":true}garbage","{\"items\":01}","{\"items\":1.}","{\"items\":1e}","{\"items\":{\"x\":true,}}"};
 for(size_t i=0;i<sizeof invalid/sizeof *invalid;i++)CHECK(!mj_document(invalid[i],strlen(invalid[i]),&root));
 const char *duplicate="{\"name\":\"one\",\"name\":\"two\"}";
 CHECK(mj_document(duplicate,strlen(duplicate),&root));CHECK(!mj_member(root,"name",&value));
 const char *surrogate="{\"name\":\"\\ud800x\"}";
 CHECK(mj_document(surrogate,strlen(surrogate),&root));CHECK(!mj_get_text(root,"name",out,sizeof out));
 CHECK(!music_unhex("c285",out,sizeof out));CHECK(!music_unhex("eda080",out,sizeof out));
 CHECK(!music_unhex("c0af",out,sizeof out));CHECK(!music_unhex("00",out,sizeof out));
 CHECK(music_unhex("c581c3b364c5ba",out,sizeof out)&&!strcmp(out,"Łódź"));
 const char *numbers="{\"total\":999999999999999999999,\"valid\":2147483647}";int n;
 CHECK(mj_document(numbers,strlen(numbers),&root));CHECK(!mj_get_int(root,"total",&n));
 CHECK(mj_get_int(root,"valid",&n)&&n==INT_MAX);
 if(!failures)puts("PASS: native music JSON direct members, Unicode controls/surrogates, bounds, truncated IDs and invalid metadata");
 return failures?1:0;
}
