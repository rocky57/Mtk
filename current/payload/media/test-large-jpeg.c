/* Synthetic 16.11 megapixel image; no private photographs are used. */
#include <stdio.h>
#include <stdlib.h>
#include <jpeglib.h>
int main(int argc,char **argv){
 if(argc!=3)return 2;
 FILE *f=fopen(argv[1],"wb");if(!f)return 1;
 struct jpeg_compress_struct c;struct jpeg_error_mgr e;
 c.err=jpeg_std_error(&e);jpeg_create_compress(&c);jpeg_stdio_dest(&c,f);
 c.image_width=4640;c.image_height=3472;c.input_components=3;c.in_color_space=JCS_RGB;
 jpeg_set_defaults(&c);jpeg_set_quality(&c,90,TRUE);
 if(atoi(argv[2]))jpeg_simple_progression(&c);
 unsigned char *row=malloc(4640*3);if(!row)return 1;
 for(unsigned i=0;i<4640;i++){row[i*3]=203;row[i*3+1]=80;row[i*3+2]=35;}
 jpeg_start_compress(&c,TRUE);
 while(c.next_scanline<c.image_height){JSAMPROW r=row;jpeg_write_scanlines(&c,&r,1);}
 jpeg_finish_compress(&c);jpeg_destroy_compress(&c);free(row);return fclose(f)!=0;
}
