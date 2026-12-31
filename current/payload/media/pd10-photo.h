/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef PD10_PHOTO_H
#define PD10_PHOTO_H
#include <png.h>
#include <sys/resource.h>
#include "pd10-vcodec-engine.h"

/* v32.7-r1: RLIMIT_AS is not a physical RAM budget on Android/Scudo. */
#include <sys/resource.h>
static inline int pd10_photo_as_limit_header(const struct rlimit *requested){
#if defined(__ANDROID__)
 (void)requested;
 return 0;
#else
 struct rlimit next=*requested, inherited;
 const rlim_t budget=(rlim_t)(192UL*1024UL*1024UL);
 if(getrlimit(RLIMIT_AS,&inherited))return -1;
 if(next.rlim_cur!=RLIM_INFINITY && next.rlim_cur<budget)next.rlim_cur=budget;
 if(next.rlim_max!=RLIM_INFINITY && next.rlim_max<next.rlim_cur)next.rlim_max=next.rlim_cur;
 if(inherited.rlim_max!=RLIM_INFINITY){
  if(next.rlim_max==RLIM_INFINITY || next.rlim_max>inherited.rlim_max)next.rlim_max=inherited.rlim_max;
  if(next.rlim_cur==RLIM_INFINITY || next.rlim_cur>next.rlim_max)next.rlim_cur=next.rlim_max;
 }
 return setrlimit(RLIMIT_AS,&next);
#endif
}

/* Decode only in the SD worker. The UI sees one verified, atomically replaced
 * 1024x600 RGB frame in tmpfs and never waits on the removable filesystem. */
#define PHOTO_INPUT_MAX (32U * 1024U * 1024U)
#define PHOTO_PNG_PIXELS 16000000ULL
#define PHOTO_JPEG_PIXELS 64000000ULL
#define PHOTO_JPEG_MEMORY (96L * 1024L * 1024L)
static const char photo_header[]="P6\n1024 600\n255\n";
static FILE *photo_open(const char *path){
 int fd=open(path,O_RDONLY|O_CLOEXEC|O_NOFOLLOW|O_NONBLOCK);struct stat st;
 if(fd<0)return NULL;
 if(fstat(fd,&st)||!S_ISREG(st.st_mode)||st.st_size<=0||st.st_size>PHOTO_INPUT_MAX){close(fd);return NULL;}
 FILE *f=fdopen(fd,"rb");if(!f)close(fd);return f;
}
static int photo_write(const char *path,const unsigned char *pixels){
 if(strlen(path)>PATH_MAX-16U)return 0;
 char name[PATH_MAX];snprintf(name,sizeof(name),"%s.XXXXXX",path);
 int fd=mkstemp(name);if(fd<0)return 0;
 FILE *f=fdopen(fd,"wb");if(!f){close(fd);unlink(name);return 0;}
 int ok=fwrite(photo_header,1,sizeof(photo_header)-1,f)==sizeof(photo_header)-1;
 if(ok)ok=fwrite(pixels,1,(size_t)W*H*3,f)==(size_t)W*H*3;
 if(fclose(f))ok=0;
 if(stopped||!ok||rename(name,path)){unlink(name);return 0;}
 return 1;
}
struct photo_fit {unsigned sw,sh,dw,dh,x0,y0,orientation,done;};
static struct photo_fit photo_fit(unsigned sw,unsigned sh,unsigned orientation){
 unsigned ow=orientation>=5?sh:sw,oh=orientation>=5?sw:sh,dw=W,dh=H;
 if((uint64_t)ow*H>(uint64_t)oh*W)dh=(unsigned)((uint64_t)oh*W/ow);
 else dw=(unsigned)((uint64_t)ow*H/oh);
 if(!dw)dw=1;if(!dh)dh=1;
 return (struct photo_fit){sw,sh,dw,dh,(W-dw)/2,(H-dh)/2,orientation,0};
}
/* Stream JPEG scanlines even for EXIF 90/270 degree rotations: an input
 * scanline fills output columns in those cases. No full-size JPEG buffer. */
static void photo_row(unsigned char *dst,const unsigned char *row,unsigned y,struct photo_fit *f){
 unsigned count=f->orientation>=5?f->dw:f->dh;
 while(f->done<count&&(uint64_t)f->done*f->sh/count==y){
  if(f->orientation>=5){
   unsigned dx=(f->orientation==6||f->orientation==7)?f->dw-1-f->done:f->done;
   for(unsigned dy=0;dy<f->dh;dy++){
    unsigned oy=(f->orientation==7||f->orientation==8)?f->dh-1-dy:dy;
    memcpy(dst+((size_t)(f->y0+oy)*W+f->x0+dx)*3,row+((uint64_t)dy*f->sw/f->dh)*3,3);
   }
  }else{
   unsigned dy=(f->orientation==3||f->orientation==4)?f->dh-1-f->done:f->done;
   for(unsigned dx=0;dx<f->dw;dx++){
    unsigned ox=(f->orientation==2||f->orientation==3)?f->dw-1-dx:dx;
    memcpy(dst+((size_t)(f->y0+dy)*W+f->x0+ox)*3,row+((uint64_t)dx*f->sw/f->dw)*3,3);
   }
  }
  f->done++;
 }
}
static unsigned exif16(const unsigned char *p,int little){return little?(unsigned)p[0]|((unsigned)p[1]<<8):((unsigned)p[0]<<8)|p[1];}
static uint32_t exif32(const unsigned char *p,int little){return little?(uint32_t)exif16(p,1)|((uint32_t)exif16(p+2,1)<<16):((uint32_t)exif16(p,0)<<16)|exif16(p+2,0);}
static unsigned photo_orientation(jpeg_saved_marker_ptr marker){
 for(;marker;marker=marker->next){
  if(marker->marker!=JPEG_APP0+1||marker->data_length<14||memcmp(marker->data,"Exif\0\0",6))continue;
  const unsigned char *p=marker->data+6;size_t n=marker->data_length-6;int le;
  if(!memcmp(p,"II",2))le=1;else if(!memcmp(p,"MM",2))le=0;else continue;
  if(exif16(p+2,le)!=42)continue;
  uint32_t off=exif32(p+4,le);if(off>n-2)continue;
  unsigned count=exif16(p+off,le);size_t start=(size_t)off+2;
  if(count>(n-start)/12)continue;
  for(unsigned i=0;i<count;i++){
   const unsigned char *v=p+start+12U*i;
   if(exif16(v,le)==0x112&&exif16(v+2,le)==3&&exif32(v+4,le)==1){unsigned o=exif16(v+8,le);if(o>=1&&o<=8)return o;}
  }
 }
 return 1;
}
struct jpg_error {struct jpeg_error_mgr mgr;jmp_buf jump;int warned;char detail[JMSG_LENGTH_MAX];};
struct photo_jpg {struct jpeg_decompress_struct c;struct jpg_error error;unsigned char *dst;FILE *file;int created;};
static void jpg_fail(j_common_ptr c){struct jpg_error *e=(struct jpg_error*)c->err;(*c->err->format_message)(c,e->detail);longjmp(e->jump,1);}
static void jpg_message(j_common_ptr c,int level){if(level<0){struct jpg_error*e=(struct jpg_error*)c->err;e->warned=1;(*c->err->format_message)(c,e->detail);}}
static int jpg(const char *in,const char *out){
 struct photo_jpg *s=calloc(1,sizeof(*s));volatile int ok=0;
 if(!s)return 3;
 s->file=photo_open(in);s->dst=calloc((size_t)W*H,3);if(!s->file||!s->dst){snprintf(s->error.detail,sizeof s->error.detail,"open/input-size/RAM: %s",strerror(errno));goto finish;}
 s->c.err=jpeg_std_error(&s->error.mgr);s->error.mgr.error_exit=jpg_fail;s->error.mgr.emit_message=jpg_message;
 if(setjmp(s->error.jump))goto finish;
 struct rlimit lim;if(getrlimit(RLIMIT_AS,&lim)==0&&(lim.rlim_cur==RLIM_INFINITY||lim.rlim_cur>120U*1024U*1024U)){lim.rlim_cur=120U*1024U*1024U;if(pd10_photo_as_limit_header(&lim)){snprintf(s->error.detail,sizeof s->error.detail,"cannot bound JPEG address space");goto finish;}}
 jpeg_create_decompress(&s->c);s->created=1;s->c.mem->max_memory_to_use=128L*1024L*1024L;
 jpeg_stdio_src(&s->c,s->file);jpeg_save_markers(&s->c,JPEG_APP0+1,65535);
 if(jpeg_read_header(&s->c,TRUE)!=JPEG_HEADER_OK)goto finish;
 if(!s->c.image_width||!s->c.image_height||s->c.image_width>12000||s->c.image_height>12000||(uint64_t)s->c.image_width*s->c.image_height>PHOTO_JPEG_PIXELS){snprintf(s->error.detail,sizeof s->error.detail,"dimensions %ux%u exceed bounds",s->c.image_width,s->c.image_height);goto finish;}
 unsigned orientation=photo_orientation(s->c.marker_list);
 s->c.out_color_space=JCS_RGB;s->c.scale_num=1;s->c.scale_denom=1;
 unsigned ow=orientation>=5?s->c.image_height:s->c.image_width,oh=orientation>=5?s->c.image_width:s->c.image_height;
 while(s->c.scale_denom<8&&ow/s->c.scale_denom>2*W&&oh/s->c.scale_denom>2*H)s->c.scale_denom*=2;
 if(!jpeg_start_decompress(&s->c)||!s->c.output_width||!s->c.output_height||s->c.output_components!=3)goto finish;
 struct photo_fit fit=photo_fit(s->c.output_width,s->c.output_height,orientation);
 /* Generic VCodec HW fast-path: use MT6575 MDP bilinear scaler + CSC for normal-orientation
  * JPEGs (HA cameras, YouTube thumbnails, SMB photos) when /dev/pd10-vcodec is available. */
 int mdp_done=0;
 if(orientation==1&&fit.sw>=16U&&fit.sh>=16U&&fit.sw<=1920U&&fit.sh<=1088U&&fit.dw>=16U&&fit.dh>=16U){
  struct pd10_vcodec_engine eng;
  pd10_vcodec_engine_init(&eng);
  if(eng.hw_mdp){
   uint32_t swe=fit.sw&~1U, she=fit.sh&~1U, dwe=fit.dw&~1U, dhe=fit.dh&~1U;
   uint32_t y_sz=swe*she, uv_sz=y_sz/4U;
   uint8_t *ybuf=malloc(y_sz), *ubuf=malloc(uv_sz), *vbuf=malloc(uv_sz);
   uint16_t *rgb565=malloc((size_t)dwe*dhe*2U);
   JSAMPARRAY row=(*s->c.mem->alloc_sarray)((j_common_ptr)&s->c,JPOOL_IMAGE,fit.sw*3,1);
   if(ybuf&&ubuf&&vbuf&&rgb565){
    int read_ok=1;
    for(uint32_t y=0;y<fit.sh&&!stopped;y++){
     if(jpeg_read_scanlines(&s->c,row,1)!=1){read_ok=0;break;}
     if(y>=she)continue;
     const unsigned char *r=row[0];
     uint8_t *yp=ybuf+(size_t)y*swe;
     for(uint32_t x=0;x<swe;x++){
      int R=r[x*3],G=r[x*3+1],B=r[x*3+2];
      yp[x]=(uint8_t)(((66*R+129*G+25*B+128)>>8)+16);
     }
     if(!(y&1U)){
      uint8_t *up=ubuf+(size_t)(y>>1)*(swe>>1);
      uint8_t *vp=vbuf+(size_t)(y>>1)*(swe>>1);
      for(uint32_t x=0;x<swe;x+=2U){
       int R=r[x*3],G=r[x*3+1],B=r[x*3+2];
       up[x>>1]=(uint8_t)(((-38*R-74*G+112*B+128)>>8)+128);
       vp[x>>1]=(uint8_t)(((112*R-94*G-18*B+128)>>8)+128);
      }
     }
    }
    if(read_ok&&!stopped&&jpeg_finish_decompress(&s->c)&&!s->error.warned){
     if(pd10_vcodec_engine_i420_to_rgb565(&eng,ybuf,ubuf,vbuf,swe,swe>>1,swe>>1,swe,she,rgb565,dwe,dwe,dhe)>=0){
      uint32_t ox=(W-dwe)/2U, oy=(H-dhe)/2U;
      for(uint32_t dy=0;dy<dhe;dy++){
       unsigned char *dp=s->dst+((size_t)(oy+dy)*W+ox)*3U;
       const uint16_t *sp=rgb565+(size_t)dy*dwe;
       for(uint32_t dx=0;dx<dwe;dx++){
        uint16_t px=sp[dx];
        dp[dx*3+0]=(unsigned char)(((px>>11)&31U)*255U/31U);
        dp[dx*3+1]=(unsigned char)(((px>>5)&63U)*255U/63U);
        dp[dx*3+2]=(unsigned char)((px&31U)*255U/31U);
       }
      }
      mdp_done=1;
     }
    }
   }
   free(ybuf);free(ubuf);free(vbuf);free(rgb565);
   pd10_vcodec_engine_close(&eng);
   if(!mdp_done)goto finish;
  }
  pd10_vcodec_engine_close(&eng);
 }
 if(!mdp_done){
  JSAMPARRAY row=(*s->c.mem->alloc_sarray)((j_common_ptr)&s->c,JPOOL_IMAGE,fit.sw*3,1);
  while(s->c.output_scanline<fit.sh&&!stopped){unsigned y=s->c.output_scanline;if(jpeg_read_scanlines(&s->c,row,1)!=1)goto finish;photo_row(s->dst,row[0],y,&fit);}
  if(stopped||fit.done!=(orientation>=5?fit.dw:fit.dh)||!jpeg_finish_decompress(&s->c)||s->error.warned)goto finish;
 }
 ok=photo_write(out,s->dst);
 if(ok)printf("PHOTO FORMAT=JPEG WIDTH=%u HEIGHT=%u ORIENTATION=%u OUTPUT=1024x600 SCALER=%s\n",s->c.image_width,s->c.image_height,orientation,mdp_done?"MDP_HW":"CPU");
finish:
 if(!ok)fprintf(stderr,"PHOTO JPEG failed: %s\n",s->error.detail[0]?s->error.detail:stopped?"cancelled":"incomplete frame or output failure");
 if(s->created)jpeg_destroy_decompress(&s->c);if(s->file)fclose(s->file);free(s->dst);free(s);
 return ok?0:3;
}
struct photo_png {png_structp png;png_infop info;FILE *file;unsigned char *data,*rgb,*dst;png_bytep *rows;};
static void photo_png_error(png_structp p,png_const_charp message){(void)message;png_longjmp(p,1);}
static void photo_png_warning(png_structp p,png_const_charp message){(void)p;(void)message;}
static void photo_png_read(png_structp p,png_bytep buf,png_size_t n){
 FILE *f=png_get_io_ptr(p);if(stopped||fread(buf,1,n,f)!=n)png_error(p,"read/cancel");
}
static int photo_png(const char *in,const char *out){
 struct photo_png *s=calloc(1,sizeof(*s));volatile int ok=0;if(!s)return 3;
 s->file=photo_open(in);if(!s->file)goto finish;
 s->png=png_create_read_struct(PNG_LIBPNG_VER_STRING,NULL,photo_png_error,photo_png_warning);if(!s->png)goto finish;
 s->info=png_create_info_struct(s->png);if(!s->info)goto finish;
 if(setjmp(png_jmpbuf(s->png)))goto finish;
 png_set_user_limits(s->png,8192,8192);png_set_chunk_cache_max(s->png,8);png_set_chunk_malloc_max(s->png,1024U*1024U);
 png_set_crc_action(s->png,PNG_CRC_ERROR_QUIT,PNG_CRC_ERROR_QUIT);
 png_set_read_fn(s->png,s->file,photo_png_read);png_read_info(s->png,s->info);
 unsigned width=png_get_image_width(s->png,s->info),height=png_get_image_height(s->png,s->info);
 int depth=png_get_bit_depth(s->png,s->info),color=png_get_color_type(s->png,s->info);
 if(!width||!height||(uint64_t)width*height>PHOTO_PNG_PIXELS)goto finish;
 if(depth==16)png_set_strip_16(s->png);
 if(color==PNG_COLOR_TYPE_PALETTE)png_set_palette_to_rgb(s->png);
 if(color==PNG_COLOR_TYPE_GRAY&&depth<8)png_set_expand_gray_1_2_4_to_8(s->png);
 int transparency=png_get_valid(s->png,s->info,PNG_INFO_tRNS)!=0;
 if(transparency)png_set_tRNS_to_alpha(s->png);
 if(color==PNG_COLOR_TYPE_GRAY||color==PNG_COLOR_TYPE_GRAY_ALPHA)png_set_gray_to_rgb(s->png);
 if(!(color&PNG_COLOR_MASK_ALPHA)&&!transparency)png_set_filler(s->png,255,PNG_FILLER_AFTER);
 (void)png_set_interlace_handling(s->png);png_read_update_info(s->png,s->info);
 size_t stride=png_get_rowbytes(s->png,s->info);
 if(png_get_bit_depth(s->png,s->info)!=8||png_get_channels(s->png,s->info)!=4||stride!=(size_t)width*4)goto finish;
 s->data=malloc(stride*height);s->rows=malloc((size_t)height*sizeof(*s->rows));s->rgb=malloc((size_t)width*3);s->dst=calloc((size_t)W*H,3);
 if(!s->data||!s->rows||!s->rgb||!s->dst)goto finish;
 for(unsigned y=0;y<height;y++)s->rows[y]=s->data+(size_t)y*stride;
 png_read_image(s->png,s->rows);png_read_end(s->png,s->info);
 struct photo_fit fit=photo_fit(width,height,1);
 for(unsigned y=0;y<height&&!stopped;y++){
  for(unsigned x=0;x<width;x++){unsigned a=s->rows[y][4*x+3];for(unsigned c=0;c<3;c++)s->rgb[3*x+c]=(unsigned char)((s->rows[y][4*x+c]*a+127)/255);}
  photo_row(s->dst,s->rgb,y,&fit);
 }
 if(stopped||fit.done!=fit.dh)goto finish;
 ok=photo_write(out,s->dst);if(ok)printf("PHOTO FORMAT=PNG WIDTH=%u HEIGHT=%u OUTPUT=1024x600\n",width,height);
finish:
 if(s->png)png_destroy_read_struct(&s->png,s->info?&s->info:NULL,NULL);if(s->file)fclose(s->file);
 free(s->data);free(s->rows);free(s->rgb);free(s->dst);free(s);
 if(!ok)fprintf(stderr,"PHOTO PNG failed: unreadable, corrupt, cancelled or above limits\n");
 return ok?0:3;
}
static int photo_ppm(const char *in,const char *out){
 FILE *f=photo_open(in);if(!f)return 2;
 char header[sizeof(photo_header)-1];unsigned char *data=malloc((size_t)W*H*3);int ok=0;
 if(data&&fread(header,1,sizeof(header),f)==sizeof(header)&&!memcmp(header,photo_header,sizeof(header))&&
    fread(data,1,(size_t)W*H*3,f)==(size_t)W*H*3&&fgetc(f)==EOF&&!ferror(f)&&!stopped)ok=photo_write(out,data);
 fclose(f);free(data);
 if(ok)puts("PHOTO FORMAT=PPM WIDTH=1024 HEIGHT=600 OUTPUT=1024x600");
 else fprintf(stderr,"PHOTO PPM failed: expected complete P6 1024x600 RGB8 frame\n");
 return ok?0:3;
}
static int photo_decode(const char *in,const char *out){
 unsigned char magic[8];FILE *f=photo_open(in);if(!f)return 2;
 size_t n=fread(magic,1,sizeof(magic),f);fclose(f);
 if(n>=2&&magic[0]==0xff&&magic[1]==0xd8)return jpg(in,out);
 if(n==8&&!png_sig_cmp(magic,0,8))return photo_png(in,out);
 if(n>=3&&!memcmp(magic,"P6\n",3))return photo_ppm(in,out);
 fprintf(stderr,"PHOTO unsupported or corrupt signature; JPEG, PNG or prepared PPM required\n");return 2;
}
#endif
