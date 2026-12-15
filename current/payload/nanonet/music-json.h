/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef PD10_MUSIC_JSON_H
#define PD10_MUSIC_JSON_H
/* Bounded JSON views. Members belong to exactly one object: a track's album
 * name/URI can never be mistaken for the track itself. No dependency or
 * allocation per token; input is validated completely before it is used. */
struct mj_view { const char *begin, *end; };
static void mj_space(const char **p,const char *end){
 while(*p<end&&strchr(" \r\n\t",**p))(*p)++;
}
static int mj_digit(unsigned char c){return c>='0'&&c<='9';}
static int mj_hex(unsigned char c){
 if(c>='0'&&c<='9')return c-'0';
 if(c>='a'&&c<='f')return c-'a'+10;
 if(c>='A'&&c<='F')return c-'A'+10;
 return -1;
}
static int mj_string_end(const char **p,const char *end){
 if(*p>=end||*(*p)++!='"')return 0;
 while(*p<end){
  unsigned char c=(unsigned char)*(*p)++;
  if(c=='"')return 1;
  if(c<32)return 0;
  if(c=='\\'){
   if(*p>=end)return 0;c=(unsigned char)*(*p)++;
   if(c=='u'){
    if(end-*p<4)return 0;
    for(unsigned i=0;i<4;i++)if(mj_hex((unsigned char)*(*p)++)<0)return 0;
   }else if(!strchr("\"\\/bfnrt",c))return 0;
  }
 }
 return 0;
}
static int mj_value(const char **p,const char *end,unsigned depth,struct mj_view *v){
 if(depth>24)return 0;mj_space(p,end);if(*p>=end)return 0;v->begin=*p;
 char c=**p;
 if(c=='"'){if(!mj_string_end(p,end))return 0;}
 else if(c=='{'||c=='['){
  char close=c=='{'?'}':']';(*p)++;mj_space(p,end);
  if(*p<end&&**p==close)(*p)++;
  else for(;;){
   struct mj_view child;
   if(c=='{'){
    if(!mj_string_end(p,end))return 0;mj_space(p,end);
    if(*p>=end||*(*p)++!=':')return 0;
   }
   if(!mj_value(p,end,depth+1,&child))return 0;mj_space(p,end);
   if(*p>=end)return 0;
   char next=*(*p)++;if(next==close)break;if(next!=',')return 0;
   mj_space(p,end);
  }
 }else if(c=='t'||c=='f'||c=='n'){
  const char *word=c=='t'?"true":c=='f'?"false":"null";size_t n=strlen(word);
  if((size_t)(end-*p)<n||memcmp(*p,word,n))return 0;*p+=n;
 }else{
  if(c=='-')(*p)++;if(*p>=end||!mj_digit((unsigned char)**p))return 0;
  if(**p=='0')(*p)++;else while(*p<end&&mj_digit((unsigned char)**p))(*p)++;
  if(*p<end&&**p=='.'){
   (*p)++;if(*p>=end||!mj_digit((unsigned char)**p))return 0;
   while(*p<end&&mj_digit((unsigned char)**p))(*p)++;
  }
  if(*p<end&&(**p=='e'||**p=='E')){
   (*p)++;if(*p<end&&(**p=='+'||**p=='-'))(*p)++;
   if(*p>=end||!mj_digit((unsigned char)**p))return 0;
   while(*p<end&&mj_digit((unsigned char)**p))(*p)++;
  }
 }
 v->end=*p;return 1;
}
static int mj_document(const char *text,size_t size,struct mj_view *v){
 const char *p=text,*end=text+size;
 if(memchr(text,0,size)||!mj_value(&p,end,0,v))return 0;
 mj_space(&p,end);return p==end&&*v->begin=='{';
}
static int mj_member(struct mj_view object,const char *name,struct mj_view *out){
 if(object.begin>=object.end||*object.begin!='{')return 0;
 const char *p=object.begin+1;int found=0;size_t length=strlen(name);
 while(p<object.end){
  mj_space(&p,object.end);if(p>=object.end)return 0;if(*p=='}')break;
  const char *start=p;if(!mj_string_end(&p,object.end))return 0;
  int match=(size_t)(p-start)==length+2&&!memcmp(start+1,name,length);
  mj_space(&p,object.end);if(p>=object.end||*p++!=':')return 0;
  struct mj_view item;if(!mj_value(&p,object.end,0,&item))return 0;
  if(match){if(found)return 0;*out=item;found=1;}
  mj_space(&p,object.end);if(p>=object.end||*p=='}')break;
  if(*p++!=',')return 0;
 }
 return found;
}
static int mj_equal(struct mj_view v,const char *text){
 return (size_t)(v.end-v.begin)==strlen(text)&&!memcmp(v.begin,text,strlen(text));
}
static int mj_integer(struct mj_view v,int *out){
 if(v.begin>=v.end||v.end-v.begin>10)return 0;unsigned value=0;
 for(const char *p=v.begin;p<v.end;p++){
  if(!mj_digit((unsigned char)*p)||value>(unsigned)INT_MAX/10U)return 0;
  value=value*10U+(unsigned)(*p-'0');if(value>(unsigned)INT_MAX)return 0;
 }
 *out=(int)value;return 1;
}
static int mj_get_int(struct mj_view v,const char *key,int *out){
 struct mj_view child;return mj_member(v,key,&child)&&mj_integer(child,out);
}
static int mj_get_bool(struct mj_view v,const char *key,int *out){
 struct mj_view child;if(!mj_member(v,key,&child))return 0;
 if(mj_equal(child,"true")){*out=1;return 1;}
 if(mj_equal(child,"false")){*out=0;return 1;}return 0;
}
static int mj_codepoint(const char **p,const char *end,uint32_t *value){
 if(end-*p<4)return 0;*value=0;
 for(unsigned i=0;i<4;i++){
  int h=mj_hex((unsigned char)*(*p)++);if(h<0)return 0;*value=(*value<<4)|(unsigned)h;
 }
 return 1;
}
static int mj_text(struct mj_view v,char *out,size_t cap){
 if(cap<1||v.end-v.begin<2||*v.begin!='"'||v.end[-1]!='"')return 0;
 const char *p=v.begin+1,*end=v.end-1;size_t used=0;int full=0;
 while(p<end){
  unsigned char bytes[4],c=(unsigned char)*p++;size_t n=1;bytes[0]=c;
  if(c=='\\'){
   if(p>=end)return 0;c=(unsigned char)*p++;
   if(c=='u'){
    uint32_t cp;if(!mj_codepoint(&p,end,&cp))return 0;
    if(cp>=0xd800&&cp<=0xdbff){
     uint32_t low;if(end-p<6||p[0]!='\\'||p[1]!='u')return 0;p+=2;
     if(!mj_codepoint(&p,end,&low)||low<0xdc00||low>0xdfff)return 0;
     cp=0x10000+((cp-0xd800)<<10)+(low-0xdc00);
    }else if(cp>=0xdc00&&cp<=0xdfff)return 0;
    if(cp<32||(cp>=127&&cp<=159))cp=' ';
    if(cp<0x80)bytes[0]=(unsigned char)cp;
    else if(cp<0x800){n=2;bytes[0]=0xc0|(cp>>6);bytes[1]=0x80|(cp&63);}
    else if(cp<0x10000){n=3;bytes[0]=0xe0|(cp>>12);bytes[1]=0x80|((cp>>6)&63);bytes[2]=0x80|(cp&63);}
    else{n=4;bytes[0]=0xf0|(cp>>18);bytes[1]=0x80|((cp>>12)&63);bytes[2]=0x80|((cp>>6)&63);bytes[3]=0x80|(cp&63);}
   }else if(strchr("bfnrt",c))bytes[0]=' ';
   else if(strchr("\"\\/",c))bytes[0]=c;
   else return 0;
  }else if(c>=128){
   p--;n=utf8_span((const unsigned char*)p);
   if(!n||(size_t)(end-p)<n)return 0;memcpy(bytes,p,n);p+=n;
   if(n==2&&bytes[0]==0xc2&&bytes[1]<0xa0){bytes[0]=' ';n=1;}
  }else if(c<32)return 0;else if(c==127)bytes[0]=' ';
  if(!full&&used+n<cap){memcpy(out+used,bytes,n);used+=n;}else full=1;
 }
 out[used]=0;return full?2:1;
}
static int mj_get_text(struct mj_view v,const char *key,char *out,size_t cap){
 struct mj_view child;if(!mj_member(v,key,&child))return 0;
 return mj_text(child,out,cap);
}
/* Caller validates the entire document first. This yields every array value,
 * including nulls, without confusing nested arrays with their outer list. */
static int mj_next(struct mj_view array,const char **cursor,struct mj_view *item){
 if(array.begin>=array.end||*array.begin!='[')return 0;
 const char *p=*cursor?*cursor:array.begin+1;mj_space(&p,array.end);
 if(p>=array.end||*p==']')return 0;if(*cursor){if(*p++!=',')return 0;mj_space(&p,array.end);}
 if(!mj_value(&p,array.end,0,item))return 0;*cursor=p;return 1;
}
#endif
