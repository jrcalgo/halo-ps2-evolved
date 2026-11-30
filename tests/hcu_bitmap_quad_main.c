#include "stream/hcu_bitmap_quad.h"
#include "render/gs.h"

#include <stdint.h>
#include <stdio.h>
#include <string.h>

static uint8_t section[1184];
static void w16(unsigned o,uint16_t v){section[o]=(uint8_t)v;section[o+1]=(uint8_t)(v>>8);}
static void w32(unsigned o,uint32_t v){w16(o,(uint16_t)v);w16(o+2,(uint16_t)(v>>16));}

static void make_tex(void)
{
	memset(section,0,sizeof section); memcpy(section,"TEXS",4); w16(4,1);
	w32(8,1); w32(12,0); w32(16,64); w32(20,96); w32(24,96); w32(28,sizeof section);
	w32(64,77); w16(68,8); w16(70,8); section[72]=GS_PSMT8; section[73]=1;
	w32(76,96); w32(80,1120); w32(84,64); w16(88,256); w32(92,0x80808080);
}

int main(int argc,char **argv)
{
	uint64_t memory[64*2]; chain_t chain; tex_section textures; hcu_bitmap_quad_state_t state;
	hcu_bitmap_vertex_t v[4]={{10,10,0,0,0x80FF8040},{50,8,1,0,0x80FF8040},
	                          {48,48,1,1,0x80FF8040},{8,50,0,1,0x80FF8040}};
	hcu_bitmap_quad_status status; uint32_t *words; uint64_t *q;
	make_tex(); if(tex_open(&textures,section,sizeof section)!=TEX_OK) return 2;
	memset(memory,0xA5,sizeof memory); chain_init(&chain,memory,64);
	memset(&state,0,sizeof state); state.tex0=GS_TEX0(10,1,GS_PSMT8,3,3,1,0,30,GS_PSMCT32,0,0,1);
	state.screen_w=640; state.screen_h=448; state.clip_w=640; state.clip_h=448;
	state.z=0x1234; state.blend=HCU_BITMAP_BLEND_ALPHA; state.texture_layers=1;
	if(argc>1 && strcmp(argv[1],"marker")==0){
		uint64_t *m;
		if(hcu_bitmap_quad_emit_marker(&chain,640,448,&(hcu_bitmap_rect){0,0,640,448},v,0)!=HCU_BITMAP_QUAD_OK) return 33;
		m=(uint64_t*)((uint8_t*)memory+32);
		if((uint32_t)m[12]!=255u || (uint32_t)(m[12]>>32)!=128u || (uint32_t)m[13]!=64u) return 34;
		return 0;
	}
	if(argc>1 && strcmp(argv[1],"pane_place")==0){
		/* A split pane's HUD is laid out in the pane's own pixels (retail: anchored to the pane's window, scaled by the
		 * HUD's multiplayer scale in CE), so placing it only offsets it into the pane: no shrink by the pane fraction. */
		hcu_bitmap_vertex_t out[4]; const hcu_bitmap_rect bottom={0,224,640,224}, quarter={320,224,320,224};
		if(hcu_bitmap_quad_place(&state,&bottom,v,out)!=0) return 40;
		if(out[0].x!=10.0f||out[0].y!=234.0f||out[2].x!=48.0f||out[2].y!=272.0f) return 41;
		if(state.clip_x!=0||state.clip_y!=224||state.clip_w!=640||state.clip_h!=224) return 42;
		if(hcu_bitmap_quad_place(&state,&quarter,v,out)!=0) return 43;
		if(out[1].x!=370.0f||out[1].y!=232.0f) return 44;
		return 0;
	}
	if(argc>1 && strcmp(argv[1],"add")==0) state.blend=HCU_BITMAP_BLEND_ADD;
	if(argc>1 && strcmp(argv[1],"opaque")==0) state.blend=HCU_BITMAP_BLEND_OPAQUE;
	if(argc>1 && strcmp(argv[1],"premultiplied")==0) state.blend=HCU_BITMAP_BLEND_PREMULTIPLIED;
	if(argc>1 && strcmp(argv[1],"source_dest_alpha")==0) state.blend=HCU_BITMAP_BLEND_SOURCE_DEST_ALPHA;
	if(argc>1 && strcmp(argv[1],"raw_add")==0) state.blend=HCU_BITMAP_BLEND_RAW_ADD;
	if(argc>1 && strcmp(argv[1],"premultiplied_overflow")==0){
		state.blend=HCU_BITMAP_BLEND_PREMULTIPLIED; chain.cap_qw=20;
		status=hcu_bitmap_quad_emit(&chain,&textures,0,&state,v);
		if(status!=HCU_BITMAP_QUAD_CAPACITY||chain.qw||chain.overflow||((uint8_t*)memory)[0]!=0xA5)return 16;
		return 0;
	}
	if(argc>1 && strcmp(argv[1],"multitexture")==0) state.texture_layers=2;
	if(argc>1 && (strcmp(argv[1],"meter_fill")==0 || strcmp(argv[1],"meter_empty")==0)){
		uint64_t *mq; uint8_t meter_test=strcmp(argv[1],"meter_fill")==0?HCU_BITMAP_ALPHA_TEST_FILL:HCU_BITMAP_ALPHA_TEST_EMPTY;
		state.alpha_test=meter_test; state.alpha_ref=77;
		status=hcu_bitmap_quad_emit(&chain,&textures,0,&state,v);
		if(status!=HCU_BITMAP_QUAD_OK||chain.qw!=31u) return 20;
		mq=(uint64_t*)((uint8_t*)memory+32);
		/* TEST set: alpha test on, GEQUAL for fill, LESS for empty, AREF 77, KEEP on fail. */
		if(mq[10]!=GS_TEST(1,meter_test==HCU_BITMAP_ALPHA_TEST_FILL?5:2,77,0,0,0,1,1)||mq[11]!=GS_A_TEST_1) return 21;
		/* TEST restored to off by a packet after both triangles; the draw itself is unchanged. */
		if(mq[54]!=GIF_TAG(1,1,0,0,GIFX_FLG_PACKED,1)||mq[56]!=GS_TEST(0,1,0,0,0,0,1,1)||mq[57]!=GS_A_TEST_1) return 22;
		if(mq[16]!=GIF_TAG(6,!state.alpha_test && state.blend!=HCU_BITMAP_BLEND_PREMULTIPLIED && state.blend!=HCU_BITMAP_BLEND_SOURCE_DEST_ALPHA,1,GS_PRIM(GSX_PRIM_TRIANGLE,1,1,0,1,0,1,0,0),GIFX_FLG_PACKED,3)||mq[17]!=0x531) return 23;
		if(((uint8_t*)memory)[chain.qw*16u]!=0xA5) return 24;
		return 0;
	}
	if(argc>1 && strcmp(argv[1],"meter_bad_ref")==0){
		state.alpha_test=7; status=hcu_bitmap_quad_emit(&chain,&textures,0,&state,v);
		if(status!=HCU_BITMAP_QUAD_INVALID||chain.qw!=0||((uint8_t*)memory)[0]!=0xA5) return 25;
		return 0;
	}
	if(argc>1 && strcmp(argv[1],"overflow")==0){chain.cap_qw=26; status=hcu_bitmap_quad_emit(&chain,&textures,0,&state,v);
		if(status!=HCU_BITMAP_QUAD_CAPACITY||chain.qw!=0||chain.overflow||((uint8_t*)memory)[0]!=0xA5) return 3;
		return 0;}
	if(argc>1 && strcmp(argv[1],"bad_uv")==0){v[2].u=1.1f; status=hcu_bitmap_quad_emit(&chain,&textures,0,&state,v);
		if(status!=HCU_BITMAP_QUAD_INVALID||chain.qw!=0||((uint8_t*)memory)[0]!=0xA5) return 4;
		return 0;}
	status=hcu_bitmap_quad_emit(&chain,&textures,0,&state,v);
	if(argc>1 && strcmp(argv[1],"multitexture")==0){
		if(status!=HCU_BITMAP_QUAD_INVALID||chain.qw!=0) return 12;
		return 0;
	}
	if(status!=HCU_BITMAP_QUAD_OK||chain.qw!=((state.blend==HCU_BITMAP_BLEND_PREMULTIPLIED || state.blend==HCU_BITMAP_BLEND_SOURCE_DEST_ALPHA)?50u:29u)) return 5;
	if(((memory[0]>>28)&7u)!=DMA_ID_CNT||(memory[0]&0xFFFFu)!=chain.qw-1u) return 6;
	words=(uint32_t*)((uint8_t*)memory+16); if((words[3]&0xFFFFu)!=chain.qw-2u) return 7;
	q=(uint64_t*)((uint8_t*)memory+32);
	if(q[0]!=GIF_TAG(7,0,0,0,GIFX_FLG_PACKED,1)||q[1]!=GIF_REGS_AD||q[3]!=GS_A_TEX0_1) return 8;
	if(q[13]!=0x18u) return 8;
	if(q[16]!=GIF_TAG(6,!state.alpha_test && state.blend!=HCU_BITMAP_BLEND_PREMULTIPLIED && state.blend!=HCU_BITMAP_BLEND_SOURCE_DEST_ALPHA,1,GS_PRIM(GSX_PRIM_TRIANGLE,1,1,0,state.blend==HCU_BITMAP_BLEND_OPAQUE?0:1,0,1,0,0),GIFX_FLG_PACKED,3)||q[17]!=0x531) return 9;
	/* Walk GIF NLOOP/NREG fields independently; DIRECT consumes initialized data exactly. */
	{
		unsigned consumed=0, direct=words[3]&0xFFFFu;
		while(consumed<direct){
			uint64_t tag=q[consumed*2u];
			unsigned loops=(unsigned)(tag&0x7FFFu), registers=(unsigned)((tag>>60)&15u);
			unsigned packet=1u+loops*(registers?registers:16u);
			if(packet>direct-consumed)return 14;
			consumed+=packet;
		}
		if(consumed+2u!=chain.qw)return 14;
		if(((uint8_t*)memory)[chain.qw*16u]!=0xA5)return 15;
	}
	{
		uint64_t expected=GS_ALPHA(0,1,0,1,0);
		if(state.blend==HCU_BITMAP_BLEND_PREMULTIPLIED)expected=GS_ALPHA(2,1,0,1,0);
		if(state.blend==HCU_BITMAP_BLEND_SOURCE_DEST_ALPHA)expected=GS_ALPHA(1,2,0,2,0);
		if(state.blend==HCU_BITMAP_BLEND_ADD)expected=GS_ALPHA(0,2,0,1,0);
		if(state.blend==HCU_BITMAP_BLEND_RAW_ADD)expected=GS_ALPHA(0,2,2,1,128);
		if(q[8]!=expected)return 13;
	}
	if(state.blend==HCU_BITMAP_BLEND_PREMULTIPLIED || state.blend==HCU_BITMAP_BLEND_SOURCE_DEST_ALPHA){
		unsigned a;
		if(q[56]!=GS_ALPHA(0,2,2,1,128)) return 30;
		/* Independently evaluate both emitted GS blend equations. Source RGB
		 * must survive zero alpha; sweep alpha scales the destination alone. */
		for(a=0;a<=128;a+=64){
			int src=73,dst=90;
			int first=state.blend==HCU_BITMAP_BLEND_PREMULTIPLIED ? dst+(-dst*(int)a)/128 : dst*(int)a/128;
			int expected=src+(state.blend==HCU_BITMAP_BLEND_PREMULTIPLIED ? dst*(128-(int)a)/128 : dst*(int)a/128);
			if(first+src!=expected) return 31;
		}
		if((q[0]>>15)&1u || (q[16]>>15)&1u || !((q[58]>>15)&1u)) return 32;
	}
	/* Modulation unity is 128: CE white must not double the texture brightness. */
	if((uint32_t)q[18]!=128u||(uint32_t)(q[18]>>32)!=64u||(uint32_t)q[19]!=32u)return 19;

	/* First vertex gets half-texel UVs, 0x80 -> GS alpha 64, and preserved depth. */
	if((uint32_t)q[20]!=8u||(uint32_t)(q[20]>>32)!=8u||(uint32_t)(q[19]>>32)!=64u||q[23]!=0x1234u) return 10;
	/* Rotated second screen vertex is emitted next and has U=7.5 texels (120 in 10.4). */
	if((uint32_t)q[26]!=120u) return 11;
	return 0;
}
