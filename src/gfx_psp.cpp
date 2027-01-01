/*
 * Snes9x - Portable Super Nintendo Entertainment System (TM) emulator.
 *
 * (c) Copyright 1996 - 2001 Gary Henderson (gary.henderson@ntlworld.com) and
 *                           Jerremy Koot (jkoot@snes9x.com)
 *
 * Super FX C emulator code 
 * (c) Copyright 1997 - 1999 Ivar (ivar@snes9x.com) and
 *                           Gary Henderson.
 * Super FX assembler emulator code (c) Copyright 1998 zsKnight and _Demo_.
 *
 * DSP1 emulator code (c) Copyright 1998 Ivar, _Demo_ and Gary Henderson.
 * C4 asm and some C emulation code (c) Copyright 2000 zsKnight and _Demo_.
 * C4 C code (c) Copyright 2001 Gary Henderson (gary.henderson@ntlworld.com).
 *
 * DOS port code contains the works of other authors. See headers in
 * individual files.
 *
 * Snes9x homepage: http://www.snes9x.com
 *
 * Permission to use, copy, modify and distribute Snes9x in both binary and
 * source form, for non-commercial purposes, is hereby granted without fee,
 * providing that this license information and copyright notice appear with
 * all copies and any derived work.
 *
 * This software is provided 'as-is', without any express or implied
 * warranty. In no event shall the authors be held liable for any damages
 * arising from the use of this software.
 *
 * Snes9x is freeware for PERSONAL USE only. Commercial users should
 * seek permission of the copyright holders first. Commercial use includes
 * charging money for Snes9x or software derived from Snes9x.
 *
 * The copyright holders request that bug fixes and improvements to the code
 * should be forwarded to them so everyone can benefit from the modifications
 * in future versions.
 *
 * Super NES and Super Nintendo Entertainment System are trademarks of
 * Nintendo Co., Limited and its subsidiary companies.
 */
 

 
#include "snes9x.h"

#include "memmap.h"
#include "ppu.h"
#include "cpuexec.h"
#include "display.h"
#include "gfx.h"
#include "apu.h"
#include "cheats.h"
#include "tile_psp.h"
#include "psp/prof.h"
#include "psp/ge_queue.h"
#include "mode7_psp.h"

#define VRAM Memory.VRAM
#define ROM_GLOBAL Memory.FillRAM




#define M7 19
#define M8 19

void ComputeClipWindows ();
static void pspDrawMode7 (bool8 sub, int bg, uint8 D);
extern int os9x_BG0,os9x_BG1,os9x_BG2,os9x_BG3,os9x_OBJ,os9x_easy,os9x_fastsprite;
extern int os9x_render;

int add_sub_mode;
int last_palette;
int current_bitshift;
int render_timestamp;

u16* clut;
u32 fixedcol16;
u32 fixedcol;
int rendering_beware_fix16;

// for OBJ & BGS
struct Vertex *vertices[3];
struct Vertex *vertices_ptr[3];
struct Vertex *vertices_end[3];
// for Blending
struct Vertex *_vertices;
struct Vertex *_vertices_ptr;

struct VertexCol *_verticesCol;
struct VertexCol *_verticesCol_ptr;
struct VertexCol *_verticesCol_end;

//s32 realZ1,realZ2;

extern void S9xSetupOBJ(void);

extern uint8 BitShifts[8][4];
extern uint8 TileShifts[8][4];
extern uint8 PaletteShifts[8][4];
extern uint8 PaletteMasks[8][4];
extern uint8 Depths[8][4];
extern uint8 BGSizes [2];

extern NormalTileRendererPSP DrawTilePtr;
extern ClippedTileRendererPSP DrawClippedTilePtr;
extern NormalTileRendererPSP DrawHiResTilePtr;
extern ClippedTileRendererPSP DrawHiResClippedTilePtr;
extern LargePixelRendererPSP DrawLargePixelPtr;

extern struct SBG BG;

extern struct SLineData LineData[240];
extern struct SLineMatrixData LineMatrixData [240];


#define ON_MAIN(N) \
(GPUPack.GFX.r212c & (1 << (N)) && \
 !(PPUPack.PPU.BG_Forced & (1 << (N))))

#define SUB_OR_ADD(N) \
(GPUPack.GFX.r2131 & (1 << (N)))

#define ON_SUB(N) \
((GPUPack.GFX.r2130 & 0x30) != 0x30 && \
 (GPUPack.GFX.r2130 & 2) && \
 (GPUPack.GFX.r212d & (1 << N)) && \
 !(PPUPack.PPU.BG_Forced & (1 << (N))))

#define ANYTHING_ON_SUB \
((GPUPack.GFX.r2130 & 0x30) != 0x30 && \
 (GPUPack.GFX.r2130 & 2) && \
 (GPUPack.GFX.r212d & 0x1f))

#define ADD_OR_SUB_ON_ANYTHING \
(GPUPack.GFX.r2131 & 0x3f)

#define BLACK BUILD_PIXEL(0,0,0)


void pspDrawTile16 (uint32 Tile, s32 x,s32 y, uint32 StartLine,
	         uint32 LineCount,short realZ2);
void pspDrawClippedTile16 (uint32 Tile, s32 x,s32 y,
		        uint32 StartPixel, uint32 Width,
		        uint32 StartLine, uint32 LineCount,short realZ2);
void pspDrawHiResTile16 (uint32 Tile, s32 x,s32 y, uint32 StartLine,
	         uint32 LineCount,short realZ2);
void pspDrawHiResClippedTile16 (uint32 Tile, s32 x,s32 y,
		        uint32 StartPixel, uint32 Width,
		        uint32 StartLine, uint32 LineCount,short realZ2);		        
		        
void pspDrawLargePixel16 (uint32 Tile, s32 x,s32 y,
		       uint32 StartPixel, uint32 Pixels,
		       uint32 StartLine, uint32 LineCount,short realZ2);



inline void pspSelectAddSubMode()  {		
	if (GPUPack.GFX.r2131 & 0x80) {
		if (GPUPack.GFX.r2131 & 0x40) {
			if (GPUPack.GFX.r2130 & 2) {
				add_sub_mode=1;
				//debug_log("tile sub 1_2");
			} else {
				add_sub_mode=2;
				// Fixed colour substraction
				//debug_log("Fixed colour substraction");
			}			
		} else {
			add_sub_mode=3;
			//debug_log("tile sub");
		}
	} else {
		if (GPUPack.GFX.r2131 & 0x40) {
			if (GPUPack.GFX.r2130 & 2) {
				add_sub_mode=4;		    
				//debug_log("tile add1_2");		    
			} else {
				add_sub_mode=5;
				// Fixed colour addition
				//debug_log("Fixed colour addition");
			}
	  } else {
	  	add_sub_mode=6;
			//debug_log("tile add");
		}
	}	
}

#define pspDrawTile16_order pspDrawTile16
#define pspDrawClippedTile16_order pspDrawClippedTile16
























































// The subscreen marks pixels without a subscreen layer with the fixed colour,
// and blending finds them again with a colour test. Palette entries that equal
// one of the fixed colours of this pass are therefore moved off by one step.
static u8 key_colours[0x8000/8];

static inline bool pspIsKeyColour(u16 col) {
	col&=0x7fff;
	return (key_colours[col>>3]>>(col&7))&1;
}

static u16 pspAvoidKeyColour(u16 col) {
	static const u16 steps[]={1<<10,1<<5,1,(1<<10)|(1<<5),(1<<10)|1,(1<<5)|1,(1<<10)|(1<<5)|1,2<<10};
	if (!pspIsKeyColour(col)) return col;
	for (unsigned int i=0;i<sizeof(steps)/sizeof(steps[0]);i++)
		if (!pspIsKeyColour(col^steps[i])) return col^steps[i];
	return col^steps[0];
}

static void pspFilterClut(u16 *c) {
	if (rendering_beware_fix16)
		for (int i=0;i<256;i++) c[i]=pspAvoidKeyColour(c[i]);
	c[0]|=0x8000;
}

// Space for one tile per 8 pixels on every line, plus the tiles that are split
// at the screen edges and by up to 5 window regions.
#define TILES_PER_LINE (256/8+12)

// Tiles a sprite can need within the current lines.
static inline int pspSpriteTiles(int Size) {
	int tiles=Size/8;
	int rows=(GPUPack.GFX.EndY-GPUPack.GFX.StartY)/8+2;
	return (rows<tiles ? rows : tiles)*(tiles+GPUPack.GFX.pCurrentClip->Count);
}

// Loads a palette into a copy that belongs to this list, as the GE may still
// have to read the palettes of earlier ones.
static void pspLoadClut(const uint16 *colors) {
	u16 *c=(u16*)ge_list_memory(256*2+16);
	if (!c) return;
	clut=(u16*)(((u32)c+15)&~15); //sceGuClutLoad needs 16 byte alignment
	memcpy(clut,colors,256*2);
	pspFilterClut(clut);
	sceGuClutLoad(256/16,clut);
}

// last_palette is the one the GE has: a number for S9xRasterPalette, or
#define PALETTE_DIRECT RASTER_PALETTES
#define PALETTE_OTHER  -1

static int run_palette;					//of the current lines
static u16 *palette_cluts[RASTER_PALETTES+1];	//those already in this list

static void pspSelectPalette(bool direct) {
	int palette=direct ? PALETTE_DIRECT : run_palette;
	if (last_palette==palette) return;
	last_palette=palette;

	if (palette_cluts[palette]) {
		if (ge_list_reserve(0)) sceGuClutLoad(256/16,palette_cluts[palette]);
		else last_palette=PALETTE_OTHER;
		return;
	}
	clut=NULL;
	pspLoadClut(direct ? DirectColourMaps[0] : S9xRasterPalette(palette));
	palette_cluts[palette]=clut;
	if (!clut) last_palette=PALETTE_OTHER;
}

void initRendering(){
	ge_list_begin(render_timestamp);
	//rendering options
				
	sceGuEnable(GU_DEPTH_TEST);
	sceGuDepthFunc(GU_GREATER);
		
	sceGuEnable(GU_ALPHA_TEST);			
	sceGuAlphaFunc(GU_EQUAL,0,0x1);

	sceGuEnable(GU_TEXTURE_2D);	
	sceGuTexFilter(GU_NEAREST,GU_NEAREST);
	
	sceGuTexFunc(GU_TFX_REPLACE,GU_TCC_RGBA);\
	sceGuClutMode(GU_PSM_5551,0,255,0);	
	
	last_palette=PALETTE_OTHER;
	memset(palette_cluts,0,sizeof(palette_cluts));
}

void endRendering(){
	ge_list_end(0);
}

void pspDrawFASTOBJS (bool8 OnMain, uint8 D, uint8 drawmode)
{

  //uint32 O;
  s32 Xs,Ys;
  uint32 BaseTile, Tile;

  GPUPack.BG.BitShift = 4;
  GPUPack.BG.TileShift = 5;
  GPUPack.BG.TileAddress = PPUPack.PPU.OBJNameBase;
  GPUPack.BG.StartPalette = 128;
  GPUPack.BG.PaletteShift = 4;
  GPUPack.BG.PaletteMask = 7;
  current_bitshift=TILE_4BIT;
  GPUPack.BG.Buffer = tile_texture[TILE_4BIT];//IPPU.TileCache8 [TILE_4BIT];
  GPUPack.BG.Buffered = IPPU.TileCached [TILE_4BIT];
  GPUPack.BG.NameSelect = PPUPack.PPU.OBJNameSelect;
  GPUPack.BG.DirectColourMode = false;
  pspSelectPalette(false);

/********************************************************/
/****************PSP STUFF*******************************/
/********************************************************/

	int num_vert=0;//8192;//0;
	int I=0;
	 for (int S = GPUPack.GFX.OBJList [I++]; S >= 0; S = GPUPack.GFX.OBJList [I++]) {
	 	int VPos = GPUPack.GFX.VPositions [S];
			int Size = GPUPack.GFX.Sizes[S];;
			if (VPos + Size <= (int) GPUPack.GFX.StartY || VPos > (int) GPUPack.GFX.EndY)  continue;

			num_vert+=pspSpriteTiles(Size);
	}


  if (!(vertices[current_bitshift]=(struct Vertex*)ge_list_memory(num_vert*2* sizeof(struct Vertex)))){
  	debug_log("not enough vertices!");
  	return;
  }
	vertices_ptr[current_bitshift]=vertices[current_bitshift];
	vertices_end[current_bitshift]=vertices_ptr[current_bitshift]+num_vert*2;

/********************************************************/
/********************************************************/
    GPUPack.GFX.Z1 = (D + 2);
    //realZ1=(int)(GPUPack.GFX.Z1);
		I=0;
    for (int S = GPUPack.GFX.OBJList [I++]; S >= 0; S = GPUPack.GFX.OBJList [I++]) {
			int VPos = GPUPack.GFX.VPositions [S];
			int Size = GPUPack.GFX.Sizes[S];
			int TileInc = 1;
			int Offset;

			if (VPos + Size <= (int) GPUPack.GFX.StartY || VPos > (int) GPUPack.GFX.EndY)
		    continue;

			//drawing sub/added sprites => palette has to be 4-7
			if (OnMain){
				if ((drawmode==1) && (PPUPack.PPU.OBJ [S].Palette < 4) ) continue;
				//drawing not sub/added sprites => palette has to be 4-7 or no add/sub in effect for OBJ
				if ((drawmode==2) && (PPUPack.PPU.OBJ [S].Palette >= 4) && SUB_OR_ADD(4)) continue;
			}

			BaseTile = PPUPack.PPU.OBJ[S].Name | (PPUPack.PPU.OBJ[S].Palette << 10);

			if (PPUPack.PPU.OBJ[S].HFlip)	{
	    	BaseTile += ((Size >> 3) - 1) | H_FLIP;
		    TileInc = -1;
			}
			if (PPUPack.PPU.OBJ[S].VFlip)  BaseTile |= V_FLIP;

			int clipcount = GPUPack.GFX.pCurrentClip->Count;
			if (!clipcount) clipcount = 1;
			
			GPUPack.GFX.Z2 = ((PPUPack.PPU.OBJ[S].Priority + 1) * 4 + D);
			short realZ2=(short)(GPUPack.GFX.Z2);//+I-1;
	
			for (int clip = 0; clip < clipcount; clip++){
		    int Left; 
		    int Right;
		    if (!GPUPack.GFX.pCurrentClip->Count){
					Left = 0;
					Right = 256;
		    }else{
					Left = GPUPack.GFX.pCurrentClip->Left [clip];
					Right = GPUPack.GFX.pCurrentClip->Right [clip];
	    	}

		    if (Right <= Left || PPUPack.PPU.OBJ[S].HPos + Size <= Left || PPUPack.PPU.OBJ[S].HPos >= Right) continue;
		    
	

		    for (int Y = 0; Y < Size; Y += 8) {
					if (VPos + Y + 7 >= (int) GPUPack.GFX.StartY && VPos + Y <= (int) GPUPack.GFX.EndY){
				    int StartLine;
				    int TileLine;
				    int LineCount;
				    int Last;
			    			    
				    if ((StartLine = VPos + Y) < (int) GPUPack.GFX.StartY) {
							StartLine = GPUPack.GFX.StartY - StartLine;
							LineCount = 8 - StartLine;
				    }else{
							StartLine = 0;
							LineCount = 8;
				    }
				    if ((Last = VPos + Y + 7 - GPUPack.GFX.EndY) > 0)
							if ((LineCount -= Last) <= 0) break;

							TileLine = StartLine;// << 3;
							Ys = (VPos + Y + StartLine);
				    	if (!PPUPack.PPU.OBJ[S].VFlip) Tile = BaseTile + (Y << 1);
				    	else Tile = BaseTile + ((Size - Y - 8) << 1);

				    	int Middle = Size >> 3;
				    	if (PPUPack.PPU.OBJ[S].HPos < Left) {
								Tile += ((Left - PPUPack.PPU.OBJ[S].HPos) >> 3) * TileInc;
								Middle -= (Left - PPUPack.PPU.OBJ[S].HPos) >> 3;
								Xs = Left ;
								if ((Offset = (Left - PPUPack.PPU.OBJ[S].HPos) & 7)) {
						    	Xs -= Offset ;
						    	int W = 8 - Offset;
						    	int Width = Right - Left;
						    	if (W > Width) W = Width;
					    		
					    		pspDrawClippedTile16 (Tile, Xs,Ys, Offset, W,TileLine, LineCount,realZ2);

			    				if (W >= Width) continue;
						    	Tile += TileInc;
						    	Middle--;
						    	Xs += 8 ;
								}	
		    			}	else Xs = PPUPack.PPU.OBJ[S].HPos ;

				    	if (PPUPack.PPU.OBJ[S].HPos + Size >= Right) {
								Middle -= ((PPUPack.PPU.OBJ[S].HPos + Size + 7) - Right) >> 3;
								Offset = (Right - (PPUPack.PPU.OBJ[S].HPos + Size)) & 7;
				    	}else Offset = 0;

				    	for (int X = 0; X < Middle; X++, Xs += 8 , Tile += TileInc){
								pspDrawTile16 (Tile, Xs,Ys, TileLine, LineCount,realZ2);
				    	}
				    	if (Offset){
								
								pspDrawClippedTile16 (Tile, Xs,Ys, 0, Offset,TileLine, LineCount,realZ2);
				    	}
					}
		    }
			}
    }
  
  
	
	if (vertices_ptr[current_bitshift]-vertices[current_bitshift]) {  			  	
  	
		sceGuTexImage(0,512,512,512,tile_texture[current_bitshift]);  	
  	sceGuDrawArray(GU_SPRITES,GU_TEXTURE_16BIT|GU_VERTEX_16BIT|GU_TRANSFORM_2D,(vertices_ptr[current_bitshift]-vertices[current_bitshift]),0,vertices[current_bitshift]);
	}			
}


void pspDrawOBJS (bool8 OnMain, uint8 D, uint8 drawmode) {
  //uint32 O;
  s32 Xs,Ys;
  int speZ;
  uint32 BaseTile, Tile;
    
  GPUPack.BG.BitShift = 4;
  current_bitshift=TILE_4BIT;
  GPUPack.BG.TileShift = 5;
  GPUPack.BG.TileAddress = PPUPack.PPU.OBJNameBase;
  GPUPack.BG.StartPalette = 128;
  GPUPack.BG.PaletteShift = 4;
  GPUPack.BG.PaletteMask = 7;
  GPUPack.BG.Buffer = tile_texture[TILE_4BIT];//IPPU.TileCache8 [TILE_4BIT];
  GPUPack.BG.Buffered = IPPU.TileCached [TILE_4BIT];
  GPUPack.BG.NameSelect = PPUPack.PPU.OBJNameSelect;
  GPUPack.BG.DirectColourMode = false;
  pspSelectPalette(false);
        
/********************************************************/	
/****************PSP STUFF*******************************/    
/********************************************************/		
			
	int num_vert=0;//8192;//0;
	int I=0;
	 for (int S = GPUPack.GFX.OBJList [I++]; S >= 0; S = GPUPack.GFX.OBJList [I++]) {
	 	int VPos = GPUPack.GFX.VPositions [S];
			int Size = GPUPack.GFX.Sizes[S];
			if (VPos + Size <= (int) GPUPack.GFX.StartY || VPos > (int) GPUPack.GFX.EndY)
		    continue;
			//drawing sub/added sprites => palette has to be 4-7			
			num_vert+=pspSpriteTiles(Size);
	}
	
	
  if (!(vertices[current_bitshift]=(struct Vertex*)ge_list_memory(num_vert*2* sizeof(struct Vertex)))){
  	debug_log("not enough vertices!");
  	return;
  }
	vertices_ptr[current_bitshift]=vertices[current_bitshift];
	vertices_end[current_bitshift]=vertices_ptr[current_bitshift]+num_vert*2;
							  				  				
/********************************************************/
/********************************************************/				
    GPUPack.GFX.Z1 = (D + 2);
    //realZ1=(int)(GPUPack.GFX.Z1);
		I=0;
    for (int S = GPUPack.GFX.OBJList [I++]; S >= 0; S = GPUPack.GFX.OBJList [I++]) {
		int VPos = GPUPack.GFX.VPositions [S];
		int Size = GPUPack.GFX.Sizes[S];
		int TileInc = 1;
		int Offset;

		if (VPos + Size <= (int) GPUPack.GFX.StartY || VPos > (int) GPUPack.GFX.EndY)
	    continue;

		//drawing sub/added sprites => palette has to be 4-7
		speZ=0;
		if (OnMain){
			if ((drawmode==1) && (PPUPack.PPU.OBJ [S].Palette < 4) ) speZ=1;
			//drawing not sub/added sprites => palette has to be 4-7 or no add/sub in effect for OBJ
			else if ((drawmode==2) && (PPUPack.PPU.OBJ [S].Palette >= 4) && SUB_OR_ADD(4)) speZ=1;									
		} 
			
			
		BaseTile = PPUPack.PPU.OBJ[S].Name | (PPUPack.PPU.OBJ[S].Palette << 10);

		if (PPUPack.PPU.OBJ[S].HFlip)	{
    		BaseTile += ((Size >> 3) - 1) | H_FLIP;
			TileInc = -1;
		}
		if (PPUPack.PPU.OBJ[S].VFlip)  BaseTile |= V_FLIP;

		int clipcount = GPUPack.GFX.pCurrentClip->Count;
		if (!clipcount) clipcount = 1;
		
		GPUPack.GFX.Z2 = ((PPUPack.PPU.OBJ[S].Priority + 1) * 4 + D);
		short realZ2;
		if (!speZ) realZ2=(short)(GPUPack.GFX.Z2);//+I-1;
		else realZ2=0;
									
	
		for (int clip = 0; clip < clipcount; clip++){
			int Left; 
			int Right;
			if (!GPUPack.GFX.pCurrentClip->Count){
					Left = 0;
					Right = 256;
			}else{
					Left = GPUPack.GFX.pCurrentClip->Left [clip];
					Right = GPUPack.GFX.pCurrentClip->Right [clip];
    		}

			if (Right <= Left || PPUPack.PPU.OBJ[S].HPos + Size <= Left || PPUPack.PPU.OBJ[S].HPos >= Right) continue;
	    
	

			for (int Y = 0; Y < Size; Y += 8) {
				if (VPos + Y + 7 >= (int) GPUPack.GFX.StartY && VPos + Y <= (int) GPUPack.GFX.EndY) {
					int StartLine;
					int TileLine;
					int LineCount;
					int Last;
			    			    
					if ((StartLine = VPos + Y) < (int) GPUPack.GFX.StartY) {
							StartLine = GPUPack.GFX.StartY - StartLine;
							LineCount = 8 - StartLine;
					} else {
							StartLine = 0;
							LineCount = 8;
					}
					if ((Last = VPos + Y + 7 - GPUPack.GFX.EndY) > 0)
							if ((LineCount -= Last) <= 0) break;

						TileLine = StartLine;// << 3;
						Ys = (VPos + Y + StartLine);
					if (!PPUPack.PPU.OBJ[S].VFlip) Tile = BaseTile + (Y << 1);
					else Tile = BaseTile + ((Size - Y - 8) << 1);

					int Middle = Size >> 3;
					if (PPUPack.PPU.OBJ[S].HPos < Left) {
						Tile += ((Left - PPUPack.PPU.OBJ[S].HPos) >> 3) * TileInc;
						Middle -= (Left - PPUPack.PPU.OBJ[S].HPos) >> 3;
						Xs = Left ;
						if ((Offset = (Left - PPUPack.PPU.OBJ[S].HPos) & 7)) {
				   			Xs -= Offset ;
				   			int W = 8 - Offset;
				   			int Width = Right - Left;
				   			if (W > Width) W = Width;
					   		
			   				pspDrawClippedTile16 (Tile, Xs,Ys, Offset, W,TileLine, LineCount,realZ2);
					   		
	    					if (W >= Width) continue;
				   			Tile += TileInc;
				   			Middle--;
				   			Xs += 8 ;
						}	
	    			}	else Xs = PPUPack.PPU.OBJ[S].HPos ;

					if (PPUPack.PPU.OBJ[S].HPos + Size >= Right) {
						Middle -= ((PPUPack.PPU.OBJ[S].HPos + Size + 7) - Right) >> 3;
						Offset = (Right - (PPUPack.PPU.OBJ[S].HPos + Size)) & 7;
					}else Offset = 0;

					for (int X = 0; X < Middle; X++, Xs += 8 , Tile += TileInc){
						pspDrawTile16 (Tile, Xs,Ys, TileLine, LineCount,realZ2);
					}
					if (Offset){
						pspDrawClippedTile16 (Tile, Xs,Ys, 0, Offset,TileLine, LineCount,realZ2);
					}
				}
		    }
		}
    }
  /*{
  	int i=0;
  	char str[32];
		tile_cache_t *p=tile_cache_first_free[TILE_4BIT];
		while (p) {i++;p=p->next;}
		sprintf(str,"cached %d free %d/%d",tile_cached[TILE_4BIT],i,i+tile_cached[TILE_4BIT]);
		info(32,12,str);	    			
	}*/
    
	if (vertices_ptr[current_bitshift]-vertices[current_bitshift]) {  	  	  	
		
		sceGuEnable(GU_STENCIL_TEST);//stencil		
		sceGuClearStencil(0);
		sceGuClear(GU_STENCIL_BUFFER_BIT);
		sceGuStencilOp( GU_KEEP, GU_INCR, GU_INCR);
		sceGuStencilFunc(GU_EQUAL,0,0xFFFFFFFF);
		sceGuTexImage(0,512,512,512,tile_texture[current_bitshift]);  	
  		sceGuDrawArray(GU_SPRITES,GU_TEXTURE_16BIT|GU_VERTEX_16BIT|GU_TRANSFORM_2D,(vertices_ptr[current_bitshift]-vertices[current_bitshift]),0,vertices[current_bitshift]);  	  	  	
	}	
	sceGuDisable(GU_STENCIL_TEST);//stencil
}


void pspDrawBackgroundMosaic (uint32 BGMode, uint32 bg, uint8 Z1, uint8 Z2) {    
	uint32 Tile;
  uint16 *SC0;
  uint16 *SC1;
  uint16 *SC2;
  uint16 *SC3;
  uint8 depths [2] = {Z1, Z2};
  
	pspSelectPalette(GPUPack.BG.DirectColourMode);
  //bg is 32x30 tile but needs more in case of clipping or scroll changing every line
	int num_vert=(GPUPack.GFX.EndY-GPUPack.GFX.StartY+1)*(256/PPUPack.PPU.Mosaic+12);
  if (!(_verticesCol=(struct VertexCol*)ge_list_memory(num_vert*2* sizeof(struct VertexCol)))){
  	debug_log("not enough vertices!");
  	return;
  }
	_verticesCol_ptr=_verticesCol;
	_verticesCol_end=_verticesCol_ptr+num_vert*2;
/***********************************************************/
/***********************************************************/
    
  if (BGMode == 0) GPUPack.BG.StartPalette = bg << 5;
  else GPUPack.BG.StartPalette = 0;
    
  SC0 = (uint16 *) &VRAM[PPUPack.PPU.BG[bg].SCBase << 1];

  if (PPUPack.PPU.BG[bg].SCSize & 1) SC1 = SC0 + 1024;
  else SC1 = SC0;

	if((SC1-(unsigned short*)VRAM)>0x10000) SC1-=0x10000;

  if (PPUPack.PPU.BG[bg].SCSize & 2) SC2 = SC1 + 1024;
  else SC2 = SC0;

	if((SC2-(unsigned short*)VRAM)>0x10000) SC2-=0x10000;


  if (PPUPack.PPU.BG[bg].SCSize & 1) SC3 = SC2 + 1024;
  else SC3 = SC2;

	if((SC3-(unsigned short*)VRAM)>0x10000) SC3-=0x10000;

  uint32 Lines;
  uint32 OffsetMask;
  uint32 OffsetShift;

  if (GPUPack.BG.TileSize == 16) {
		OffsetMask = 0x3ff;
		OffsetShift = 4;
  } else {
		OffsetMask = 0x1ff;
		OffsetShift = 3;
  }

  for (uint32 Y = GPUPack.GFX.StartY; Y <= GPUPack.GFX.EndY; Y += Lines) {
		uint32 VOffset = LineData [Y].BG[bg].VOffset;
		uint32 HOffset = LineData [Y].BG[bg].HOffset;
		uint32 MosaicOffset = Y % PPUPack.PPU.Mosaic;

		for (Lines = 1; Lines < PPUPack.PPU.Mosaic - MosaicOffset; Lines++)
	    if ((VOffset != LineData [Y + Lines].BG[bg].VOffset) || (HOffset != LineData [Y + Lines].BG[bg].HOffset)) break;
	
		uint32 MosaicLine = VOffset + Y - MosaicOffset;

		if (Y + Lines > GPUPack.GFX.EndY) Lines = GPUPack.GFX.EndY + 1 - Y;
		uint32 VirtAlign = (MosaicLine & 7);// << 3;
	
		uint16 *b1;
		uint16 *b2;

		uint32 ScreenLine = MosaicLine >> OffsetShift;
		uint32 Rem16 = MosaicLine & 15;

		if (ScreenLine & 0x20) b1 = SC2, b2 = SC3;
		else b1 = SC0, b2 = SC1;

		b1 += (ScreenLine & 0x1f) << 5;
		b2 += (ScreenLine & 0x1f) << 5;
		uint16 *t;
		uint32 Left = 0;
		uint32 Right = 256;

		uint32 ClipCount = GPUPack.GFX.pCurrentClip->Count;
		uint32 HPos = HOffset;
		uint32 PixWidth = PPUPack.PPU.Mosaic;

		if (!ClipCount) ClipCount = 1;

		for (uint32 clip = 0; clip < ClipCount; clip++) {
	    if (GPUPack.GFX.pCurrentClip->Count) {
				Left = GPUPack.GFX.pCurrentClip->Left [clip];
				Right = GPUPack.GFX.pCurrentClip->Right [clip];
				uint32 r = Left % PPUPack.PPU.Mosaic;
				HPos = HOffset + Left;
				PixWidth = PPUPack.PPU.Mosaic - r;
	    }
	    //uint32 s = Y * GPUPack.GFX.PPL + Left * GPUPack.GFX.PixSize;
	    s32 Xt=Left;
	    s32 Yt=Y;
	    for (uint32 x = Left; x < Right; x += PixWidth, /*s += PixWidth * GPUPack.GFX.PixSize*/Xt+=PixWidth,HPos += PixWidth, PixWidth = PPUPack.PPU.Mosaic) {
				uint32 Quot = (HPos & OffsetMask) >> 3;

				if (x + PixWidth >= Right) PixWidth = Right - x;

				if (GPUPack.BG.TileSize == 8) {
		    	if (Quot > 31) t = b2 + (Quot & 0x1f);
		    	else t = b1 + Quot;
				} else {
		    	if (Quot > 63) t = b2 + ((Quot >> 1) & 0x1f);
		    	else t = b1 + (Quot >> 1);
				}

				Tile = READ_2BYTES (t);
				GPUPack.GFX.Z1 = GPUPack.GFX.Z2 = depths [(Tile & 0x2000) >> 13];
				//realZ1=(int)GPUPack.GFX.Z1;realZ2=(int)GPUPack.GFX.Z2;
				short realZ2=(short)GPUPack.GFX.Z2;

				// pspDraw tile...
				if (GPUPack.BG.TileSize != 8)	{
		    	if (Tile & H_FLIP) {
						// Horizontal flip, but what about vertical flip ?
						if (Tile & V_FLIP) {
			    		// Both horzontal & vertical flip
			    		if (Rem16 < 8) {
								pspDrawLargePixel16 (Tile + 17 - (Quot & 1), Xt,Yt,HPos & 7, PixWidth,VirtAlign, Lines,realZ2);
			    		} else {
								pspDrawLargePixel16 (Tile + 1 - (Quot & 1), Xt,Yt,HPos & 7, PixWidth,VirtAlign, Lines,realZ2);
					    }
						} else {
			    		// Horizontal flip only
			    		if (Rem16 > 7) {
								pspDrawLargePixel16 (Tile + 17 - (Quot & 1), Xt,Yt,HPos & 7, PixWidth,VirtAlign, Lines,realZ2);
			    		} else {
								pspDrawLargePixel16 (Tile + 1 - (Quot & 1), Xt,Yt,HPos & 7, PixWidth,VirtAlign, Lines,realZ2);
			    		}
						}
		    	} else {
						// No horizontal flip, but is there a vertical flip ?
						if (Tile & V_FLIP) {
				    	// Vertical flip only
				    	if (Rem16 < 8) {
								pspDrawLargePixel16 (Tile + 16 + (Quot & 1), Xt,Yt,HPos & 7, PixWidth,VirtAlign, Lines,realZ2);
				    	} else {
								pspDrawLargePixel16 (Tile + (Quot & 1), Xt,Yt,HPos & 7, PixWidth,VirtAlign, Lines,realZ2);
				    	}
						} else {
				    	// Normal unflipped
				    	if (Rem16 > 7) {
								pspDrawLargePixel16 (Tile + 16 + (Quot & 1), Xt,Yt,HPos & 7, PixWidth,VirtAlign, Lines,realZ2);
				    	} else {
								pspDrawLargePixel16 (Tile + (Quot & 1), Xt,Yt,HPos & 7, PixWidth,VirtAlign, Lines,realZ2);
				    	}
						}
		    	}
				} else 	pspDrawLargePixel16 (Tile, Xt,Yt, HPos & 7, PixWidth,VirtAlign, Lines,realZ2);
	    }
		}
  }
  
  //render
	if (_verticesCol_ptr-_verticesCol) {

		sceGuTexImage(0,512,512,512,tile_texture[current_bitshift]);
  	sceGuDrawArray(GU_SPRITES,GU_TEXTURE_16BIT/*GU_COLOR_5551*/|GU_VERTEX_16BIT|GU_TRANSFORM_2D,(_verticesCol_ptr-_verticesCol),0,_verticesCol);

	}
}


void pspDrawBackgroundMode5 (uint32 /* BGMODE */, uint32 bg, uint8 Z1, uint8 Z2) {
  GPUPack.GFX.Pitch = GPUPack.GFX.RealPitch;
  GPUPack.GFX.PPL = GPUPack.GFX.PPLx2 >> 1;
  uint8 depths [2] = {Z1, Z2};

  uint32 Tile;
  uint16 *SC0;
  uint16 *SC1;
  uint16 *SC2;
  uint16 *SC3;
  uint32 Width;

	pspSelectPalette(GPUPack.BG.DirectColourMode);

  //bg is 32x30 tile but needs more in case of clipping or scroll changing every line
	int num_vert=(GPUPack.GFX.EndY-GPUPack.GFX.StartY+1)*TILES_PER_LINE*2;
  if (!(vertices[current_bitshift]=(struct Vertex*)ge_list_memory(num_vert*2* sizeof(struct Vertex)))){
  	debug_log("not enough vertices!");
  	return;
  }
	vertices_ptr[current_bitshift]=vertices[current_bitshift];
	vertices_end[current_bitshift]=vertices_ptr[current_bitshift]+num_vert*2;

/********************************************************/
/********************************************************/
    
  GPUPack.BG.StartPalette = 0;
                   
	
    

	SC0 = (uint16 *) &VRAM[PPUPack.PPU.BG[bg].SCBase << 1];
  if ((PPUPack.PPU.BG[bg].SCSize & 1)) SC1 = SC0 + 1024;
  else SC1 = SC0;

	if((SC1-(unsigned short*)VRAM)>0x10000) SC1=(uint16*)&VRAM[(((uint8*)SC1)-VRAM)%0x10000];

	if ((PPUPack.PPU.BG[bg].SCSize & 2)) SC2 = SC1 + 1024;
	else SC2 = SC0;

	if((SC2-(unsigned short*)VRAM)>0x10000) SC2=(uint16*)&VRAM[(((uint8*)SC2)-VRAM)%0x10000];

	if ((PPUPack.PPU.BG[bg].SCSize & 1)) SC3 = SC2 + 1024;
	else SC3 = SC2;
    
	if((SC3-(unsigned short*)VRAM)>0x10000) SC3=(uint16*)&VRAM[(((uint8*)SC3)-VRAM)%0x10000];


	int Lines;
  int endy = GPUPack.GFX.EndY;

  for (int Y = GPUPack.GFX.StartY; Y <= endy; Y += Lines) {
		int y = Y;
		uint32 VOffset = LineData [y].BG[bg].VOffset;
		uint32 HOffset = LineData [y].BG[bg].HOffset;
		int VirtAlign = (Y + VOffset) & 7;
	
		for (Lines = 1; Lines < 8 - VirtAlign; Lines++)
	    if ((VOffset != LineData [y + Lines].BG[bg].VOffset) || (HOffset != LineData [y + Lines].BG[bg].HOffset)) break;

		HOffset <<= 1;
		if (Y + Lines > endy) Lines = endy + 1 - Y;
	//	VirtAlign <<= 3;
	
		int ScreenLine = (VOffset + Y) >> (GPUPack.BG.TileSize == 16 ? 4 : 3);
		int t1;
		int t2;
		if (((VOffset + Y) & 15) > 7) {
			t1 = 16;
			t2 = 0;
		} else {
			t1 = 0;
		  t2 = 16;
		}
		uint16 *b1;
		uint16 *b2;
	
		if (ScreenLine & 0x20) b1 = SC2, b2 = SC3;
		else b1 = SC0, b2 = SC1;
	
		b1 += (ScreenLine & 0x1f) << 5;
		b2 += (ScreenLine & 0x1f) << 5;
	
		int clipcount = GPUPack.GFX.pCurrentClip->Count;
		if (!clipcount) clipcount = 1;
		for (int clip = 0; clip < clipcount; clip++) {
	    int Left;
	    int Right;

	    if (!GPUPack.GFX.pCurrentClip->Count) {
				Left = 0;
				Right = 512;
	    } else {
				Left = GPUPack.GFX.pCurrentClip->Left [clip]* 2;
				Right = GPUPack.GFX.pCurrentClip->Right [clip] * 2;

				if (Right <= Left) continue;
	    }

	    //uint32 s = (Left>>1) * GPUPack.GFX.PixSize + Y * 256;//GPUPack.GFX.PPL;
	    s32 Xt=Left>>1;
	    s32 Yt=Y;
	    uint32 HPos = (HOffset + Left * 1) & 0x3ff;

	    uint32 Quot = HPos >> 3;
	    uint32 Count = 0;
	    
	    uint16 *t;
	    if (Quot > 63) t = b2 + ((Quot >> 1) & 0x1f);
	    else t = b1 + (Quot >> 1);

	    Width = Right - Left;
	    // Left hand edge clipped tile
	    if (HPos & 7) {
				int Offset = (HPos & 7);
				Count = 8 - Offset;
				if (Count > Width) Count = Width;
				//s -= Offset>>1;
				Xt-=Offset>>1;
				Tile = READ_2BYTES (t);
				GPUPack.GFX.Z1 = GPUPack.GFX.Z2 = depths [(Tile & 0x2000) >> 13];
				//realZ1=(int)GPUPack.GFX.Z1;realZ2=(int)GPUPack.GFX.Z2;
				short realZ2=(short)GPUPack.GFX.Z2;
				if (GPUPack.BG.TileSize == 8) {
		    	if (!(Tile & H_FLIP)) {
						// Normal, unflipped
						pspDrawHiResClippedTile16 (Tile + (Quot & 1), Xt,Yt, Offset, Count, VirtAlign, Lines,realZ2);
		    	} else {
						// H flip
						pspDrawHiResClippedTile16 (Tile + 1 - (Quot & 1),Xt,Yt, Offset, Count, VirtAlign, Lines,realZ2);
		    	}
				} else {
		    	if (!(Tile & (V_FLIP | H_FLIP))) {
						// Normal, unflipped
						pspDrawHiResClippedTile16 (Tile + t1 + (Quot & 1), Xt,Yt, Offset, Count, VirtAlign, Lines,realZ2);
		    	} else
		    	if (Tile & H_FLIP) {
						if (Tile & V_FLIP) {
			    		// H & V flip
			    		pspDrawHiResClippedTile16 (Tile + t2 + 1 - (Quot & 1), Xt,Yt, Offset, Count, VirtAlign, Lines,realZ2);
						} else {
			    		// H flip only
			    		pspDrawHiResClippedTile16 (Tile + t1 + 1 - (Quot & 1), Xt,Yt, Offset, Count, VirtAlign, Lines,realZ2);
						}
		    	} else {
						// V flip only
						pspDrawHiResClippedTile16 (Tile + t2 + (Quot & 1), Xt,Yt, Offset, Count, VirtAlign, Lines,realZ2);
		    	}
				}

				t += Quot & 1;
				if (Quot == 63) t = b2;
				else if (Quot == 127) t = b1;
				Quot++;
				//s += 4;
				Xt+=4;
	    }

	    // Middle, unclipped tiles
	    Count = Width - Count;
	    int Middle = Count >> 3;
	    Count &= 7;
	    for (int C = Middle; C > 0; Xt+=4/*s += 4*/, Quot++, C--) {
				Tile = READ_2BYTES(t);
				GPUPack.GFX.Z1 = GPUPack.GFX.Z2 = depths [(Tile & 0x2000) >> 13];
				//realZ1=(int)GPUPack.GFX.Z1;realZ2=(int)GPUPack.GFX.Z2;
				short realZ2=(short)GPUPack.GFX.Z2;
				if (GPUPack.BG.TileSize == 8) {
		    	if (!(Tile & H_FLIP)) {
						// Normal, unflipped
						pspDrawHiResTile16 (Tile + (Quot & 1),Xt,Yt, VirtAlign, Lines,realZ2);
		    	} else {
						// H flip
						pspDrawHiResTile16 (Tile + 1 - (Quot & 1), Xt,Yt, VirtAlign, Lines,realZ2);
		    	}
				} else {
		    	if (!(Tile & (V_FLIP | H_FLIP))) {
						// Normal, unflipped
						pspDrawHiResTile16 (Tile + t1 + (Quot & 1),Xt,Yt, VirtAlign, Lines,realZ2);
		    	} else if (Tile & H_FLIP) {
						if (Tile & V_FLIP) {
				    	// H & V flip
				    	pspDrawHiResTile16 (Tile + t2 + 1 - (Quot & 1), Xt,Yt, VirtAlign, Lines,realZ2);
						} else {			 
				    	// H flip only
			  	  	pspDrawHiResTile16 (Tile + t1 + 1 - (Quot & 1), Xt,Yt, VirtAlign, Lines,realZ2);
						}
			    } else {
						// V flip only
						pspDrawHiResTile16 (Tile + t2 + (Quot & 1), Xt,Yt, VirtAlign, Lines,realZ2);
			    }
				}

				t += Quot & 1;
				if (Quot == 63) t = b2;
				else if (Quot == 127) t = b1;
			}

	    // Right-hand edge clipped tiles
	    if (Count) {
				Tile = READ_2BYTES(t);
				GPUPack.GFX.Z1 = GPUPack.GFX.Z2 = depths [(Tile & 0x2000) >> 13];
				//realZ1=(int)GPUPack.GFX.Z1;realZ2=(int)GPUPack.GFX.Z2;
				short realZ2=(short)GPUPack.GFX.Z2;
				if (GPUPack.BG.TileSize == 8) {
		    	if (!(Tile & H_FLIP)) {
						// Normal, unflipped
						pspDrawHiResClippedTile16 (Tile + (Quot & 1), Xt,Yt, 0, Count, VirtAlign, Lines,realZ2);
		    	} else {
						// H flip
						pspDrawHiResClippedTile16 (Tile + 1 - (Quot & 1), Xt,Yt, 0, Count, VirtAlign, Lines,realZ2);
		    	}
				} else {
		    	if (!(Tile & (V_FLIP | H_FLIP))) {
						// Normal, unflipped
						pspDrawHiResClippedTile16 (Tile + t1 + (Quot & 1), Xt,Yt, 0, Count, VirtAlign, Lines,realZ2);
		    	} else if (Tile & H_FLIP) {
						if (Tile & V_FLIP) {
			    		// H & V flip
			    		pspDrawHiResClippedTile16 (Tile + t2 + 1 - (Quot & 1), Xt,Yt, 0, Count, VirtAlign, Lines,realZ2);
						} else {
			    		// H flip only
			    		pspDrawHiResClippedTile16 (Tile + t1 + 1 - (Quot & 1), Xt,Yt, 0, Count, VirtAlign, Lines,realZ2);
						}
		    	} else {
						// V flip only
						pspDrawHiResClippedTile16 (Tile + t2 + (Quot & 1), Xt,Yt, 0, Count, VirtAlign, Lines,realZ2);
		    	}
				}
	    }
		}
  }
  GPUPack.GFX.Pitch = GPUPack.GFX.RealPitch;
  GPUPack.GFX.PPL = GPUPack.GFX.PPLx2 >> 1;
  
  //render
	if (vertices_ptr[current_bitshift]-vertices[current_bitshift]) {  	
  	
		sceGuTexImage(0,512,512,512,tile_texture[current_bitshift]);
  	sceGuDrawArray(GU_SPRITES,GU_TEXTURE_16BIT|GU_VERTEX_16BIT|GU_TRANSFORM_2D,(vertices_ptr[current_bitshift]-vertices[current_bitshift]),0,vertices[current_bitshift]);
	}
}
 void pspDrawBackgroundOffset (uint32 BGMode, uint32 bg, uint8 Z1, uint8 Z2);
//#define DEBUG_DRAWBACKGROUND
void pspDrawBackground (uint32 BGMode, uint32 bg, uint8 Z1, uint8 Z2) {		

  GPUPack.BG.TileSize = BGSizes [PPUPack.PPU.BG[bg].BGSize];
  GPUPack.BG.BitShift = BitShifts[BGMode][bg];  
  GPUPack.BG.TileShift = TileShifts[BGMode][bg];
  GPUPack.BG.TileAddress = PPUPack.PPU.BG[bg].NameBase << 1;
  GPUPack.BG.NameSelect = 0;
  current_bitshift=Depths [BGMode][bg];  
  GPUPack.BG.Buffer = tile_texture[current_bitshift];//IPPU.TileCache8 [Depths [BGMode][bg]];
  GPUPack.BG.Buffered = IPPU.TileCached [Depths [BGMode][bg]];
  GPUPack.BG.PaletteShift = PaletteShifts[BGMode][bg];
  GPUPack.BG.PaletteMask = PaletteMasks[BGMode][bg];
  GPUPack.BG.DirectColourMode = (BGMode == 3 || BGMode == 4) && bg == 0 && (GPUPack.GFX.r2130 & 1);
  
  if (GPUPack.BG.DirectColourMode) { 
		if (IPPU.DirectColourMapsNeedRebuild) S9xBuildDirectColourMaps (); 
    GPUPack.GFX.ScreenColors = DirectColourMaps[0];           	    	
  } 
  else GPUPack.GFX.ScreenColors = &IPPU.ScreenColors[0];

/********************************************************/  
/********************************************************/
  
/********************************************************/
/********************************************************/

  if (PPUPack.PPU.BGMosaic [bg] && PPUPack.PPU.Mosaic > 1){
#ifdef DEBUG_DRAWBACKGROUND  	
{char str[32];
sprintf(str,"BGMode : %d mosaic",BGMode);
pgPrintBG(0,10,0xffff,str);	    	
}  	
#endif
  	
		pspDrawBackgroundMosaic (BGMode, bg, Z1, Z2);
		//debug_log("mosaic mode not supported");
		return;
  }
  switch (BGMode) {
    case 2: if (Settings.WrestlemaniaArcade) break;
    case 4: // Used by Puzzle Bobble
    	// Not used in psp hardware mode, since it's not really fit 
      pspDrawBackgroundOffset (BGMode, bg, Z1, Z2);
			return;
    case 5:
    case 6: // XXX: is also offset per tile.				
#ifdef DEBUG_DRAWBACKGROUND    
{char str[32];
sprintf(str,"BGMode : %d mode5",BGMode);
pgPrintBG(0,10,0xffff,str);	    	
}  	    
#endif
	    pspDrawBackgroundMode5 (BGMode, bg, Z1, Z2);
	    return;				
  }
#ifdef DEBUG_DRAWBACKGROUND  
{char str[32];
sprintf(str,"BGMode : %d",BGMode);
pgPrintBG(0,10,0xffff,str);	    	
}  	  
#endif
  uint32 Tile;
  uint16 *SC0;
  uint16 *SC1;
  uint16 *SC2;
  uint16 *SC3;
  uint32 Width;
  uint8 depths [2] = {Z1, Z2};
  
  
	pspSelectPalette(GPUPack.BG.DirectColourMode);
  //bg is 32x30 tile but needs more in case of clipping or scroll changing every line
	int num_vert=(GPUPack.GFX.EndY-GPUPack.GFX.StartY+1)*TILES_PER_LINE;			
  if (!(vertices[current_bitshift]=(struct Vertex*)ge_list_memory(num_vert*2* sizeof(struct Vertex)))){
  	debug_log("not enough vertices!");
  	return;
  }
	vertices_ptr[current_bitshift]=vertices[current_bitshift];
	vertices_end[current_bitshift]=vertices_ptr[current_bitshift]+num_vert*2;
	
    

  if (BGMode == 0) GPUPack.BG.StartPalette = bg << 5;
  else GPUPack.BG.StartPalette = 0;
	                				
	SC0 = (uint16 *) &VRAM[PPUPack.PPU.BG[bg].SCBase << 1];

  if (PPUPack.PPU.BG[bg].SCSize & 1) SC1 = SC0 + 1024;
  else SC1 = SC0;
  
  if(SC1>=(unsigned short*)(VRAM+0x10000))		SC1=(uint16*)&VRAM[((uint8*)SC1-&VRAM[0])%0x10000];

  if (PPUPack.PPU.BG[bg].SCSize & 2) SC2 = SC1 + 1024;
  else SC2 = SC0;

  if (PPUPack.PPU.BG[bg].SCSize & 1) SC3 = SC2 + 1024;
	else SC3 = SC2;
	
	if((SC3-(unsigned short*)VRAM)>0x10000)		SC3-=0x10000;
    
  int Lines;
  int OffsetMask;
  int OffsetShift;
  bool BGTileSizeis8=GPUPack.BG.TileSize == 8;
  if (GPUPack.BG.TileSize == 16){
		OffsetMask = 0x3ff;
		OffsetShift = 4;
	}else{
		OffsetMask = 0x1ff;
		OffsetShift = 3;
  }

  for (uint32 Y = GPUPack.GFX.StartY; Y <= GPUPack.GFX.EndY; Y += Lines) {
		uint32 VOffset = LineData [Y].BG[bg].VOffset;
		uint32 HOffset = LineData [Y].BG[bg].HOffset;
		int VirtAlign = (Y + VOffset) & 7;
	
		for (Lines = 1; Lines < 8 - VirtAlign; Lines++)
	    if ((VOffset != LineData [Y + Lines].BG[bg].VOffset) ||	(HOffset != LineData [Y + Lines].BG[bg].HOffset)) break;

		if (Y + Lines > GPUPack.GFX.EndY) Lines = GPUPack.GFX.EndY + 1 - Y;

		uint32 ScreenLine = (VOffset + Y) >> OffsetShift;
		uint32 t1;
		uint32 t2;
		if (((VOffset + Y) & 15) > 7){
	    t1 = 16;
	    t2 = 0;
		}else{
	    t1 = 0;
	    t2 = 16;
		}
		uint16 *b1;
		uint16 *b2;

		if (ScreenLine & 0x20) b1 = SC2, b2 = SC3;
		else b1 = SC0, b2 = SC1;

		b1 += (ScreenLine & 0x1f) << 5;
		b2 += (ScreenLine & 0x1f) << 5;

		int clipcount = GPUPack.GFX.pCurrentClip->Count;
		if (!clipcount) clipcount = 1;
		for (int clip = 0; clip < clipcount; clip++) {
	    uint32 Left;
	    uint32 Right;


	    if (!GPUPack.GFX.pCurrentClip->Count) {
				Left = 0;
				Right = 256;
	    } else {
				Left = GPUPack.GFX.pCurrentClip->Left [clip];
				Right = GPUPack.GFX.pCurrentClip->Right [clip];

				if (Right <= Left) continue;
	    }	    
#ifndef RELEASE	    
{char st[16];
	sprintf(st,"L%d-R%d",Left,Right);
info(32,1,st);
}	    	    
#endif	    	    
	    //uint32 sGP32 = Left  + Y*256;
	    s32 Xt=Left;
	    s32 Yt=Y;
	    uint32 HPos = (HOffset + Left) & OffsetMask;

	    uint32 Quot = HPos >> 3;
	    uint32 Count = 0;
	    
	    uint16 *t;
		
	    if (BGTileSizeis8) {
				if (Quot > 31) t = b2 + (Quot & 0x1f);
				else t = b1 + Quot;
	    } else {
				if (Quot > 63) t = b2 + ((Quot >> 1) & 0x1f);
				else t = b1 + (Quot >> 1);
	    }

	    Width = Right - Left;
	    // Left hand edge clipped tile
	    if (HPos & 7) {
				uint32 Offset = (HPos & 7);
				Count = 8 - Offset;
				if (Count > Width) Count = Width;
				
				Xt-=Offset;//sGP32 -= Offset ;
				Tile = READ_2BYTES(t);
				GPUPack.GFX.Z1 = GPUPack.GFX.Z2 = depths [(Tile & 0x2000) >> 13];
				//realZ1=(int)GPUPack.GFX.Z1;realZ2=(int)GPUPack.GFX.Z2;
				short realZ2=(short)GPUPack.GFX.Z2;		
				if (BGTileSizeis8) pspDrawClippedTile16_order (Tile, Xt,Yt, Offset, Count, VirtAlign, Lines,realZ2);
				else {
					if (!(Tile & (V_FLIP | H_FLIP))) {
						// Normal, unflipped
						pspDrawClippedTile16_order(Tile + t1 + (Quot & 1),Xt,Yt, Offset, Count, VirtAlign, Lines,realZ2);
			    } else if (Tile & H_FLIP) {
						if (Tile & V_FLIP) {
				    	// H & V flip
				    	pspDrawClippedTile16_order (Tile + t2 + 1 - (Quot & 1),Xt,Yt, Offset, Count, VirtAlign, Lines,realZ2);
						} else {
				    	// H flip only
				    	pspDrawClippedTile16_order (Tile + t1 + 1 - (Quot & 1),Xt,Yt, Offset, Count, VirtAlign, Lines,realZ2);
						}
			    } else {
						// V flip only
						pspDrawClippedTile16_order (Tile + t2 + (Quot & 1), Xt,Yt,Offset, Count, VirtAlign, Lines,realZ2);
					}
				}

				if (GPUPack.BG.TileSize == 8) {
		    	t++;
		    	if (Quot == 31) t = b2;
		    	else if (Quot == 63) t = b1;
				} else {
		    	t += Quot & 1;
		    	if (Quot == 63)t = b2;
		    	else if (Quot == 127)
					t = b1;
				}
				Quot++;
				//sGP32 += 8 ;
				Xt+=8;
	  	}
	    // Middle, unclipped tiles
	    Count = Width - Count;
	    int Middle = Count >> 3;//count/8
//char st[16];
//sprintf(st,"count=%d;middle=%d",Count,Middle);count=256;middle=32
//pgPrintBG(0,1,(31<<10)|(31<<5)|31,st);
	    Count &= 7;
	    for (int C = Middle; C > 0;/*sGP32 += 8*/Xt+=8 ,  Quot++, C--) {
				Tile = READ_2BYTES(t);
				GPUPack.GFX.Z1 = GPUPack.GFX.Z2 = depths [(Tile & 0x2000) >> 13];
				//realZ1=(int)GPUPack.GFX.Z1;realZ2=(int)GPUPack.GFX.Z2;
				short realZ2=(short)GPUPack.GFX.Z2;	
				if (!BGTileSizeis8) {
		    	if (Tile & H_FLIP) {
						// Horizontal flip, but what about vertical flip ?
						if (Tile & V_FLIP) {
			    		// Both horzontal & vertical flip
			    		pspDrawTile16_order (Tile + t2 + 1 - (Quot & 1), Xt,Yt,VirtAlign, Lines,realZ2);
						} else {
			    		// Horizontal flip only
			    		pspDrawTile16_order (Tile + t1 + 1 - (Quot & 1), Xt,Yt,VirtAlign, Lines,realZ2);
						}
		    	} else {
						// No horizontal flip, but is there a vertical flip ?
						if (Tile & V_FLIP) {
			    		// Vertical flip only
			    		pspDrawTile16_order (Tile + t2 + (Quot & 1), Xt,Yt,VirtAlign, Lines,realZ2);
						} else {
			    		// Normal unflipped
			    		pspDrawTile16_order (Tile + t1 + (Quot & 1), Xt,Yt,VirtAlign, Lines,realZ2);
						}
		    	}
				} else {
		    	pspDrawTile16_order (Tile, Xt,Yt, VirtAlign, Lines,realZ2);		
				}
		
				if (BGTileSizeis8) {
		    		t++;
		    		if (Quot == 31) t = b2;
		    		else if (Quot == 63)
						t = b1;
				} else {
		    		t += Quot & 1;
		    		if (Quot == 63) t = b2;
		    		else if (Quot == 127)
						t = b1;
				}
	    }
	    // Right-hand edge clipped tiles
	    if (Count) {
	    	Tile = READ_2BYTES(t);
	    	GPUPack.GFX.Z1 = GPUPack.GFX.Z2 = depths [(Tile & 0x2000) >> 13];
	    	//realZ1=(int)GPUPack.GFX.Z1;realZ2=(int)GPUPack.GFX.Z2;
				short realZ2=(short)GPUPack.GFX.Z2;
				if (BGTileSizeis8) pspDrawClippedTile16_order (Tile, Xt,Yt, 0, Count, VirtAlign, Lines,realZ2);
				else {
		    	if (!(Tile & (V_FLIP | H_FLIP))) {
						// Normal, unflipped
						pspDrawClippedTile16_order (Tile + t1 + (Quot & 1), Xt,Yt, 0, Count, VirtAlign, Lines,realZ2);
		    	}else if (Tile & H_FLIP) {
						if (Tile & V_FLIP) {
			   			// H & V flip
			   			pspDrawClippedTile16_order (Tile + t2 + 1 - (Quot & 1),Xt,Yt, 0, Count, VirtAlign, Lines,realZ2);
						} else {
			   			// H flip only
			   			pspDrawClippedTile16_order (Tile + t1 + 1 - (Quot & 1),Xt,Yt, 0, Count, VirtAlign, Lines,realZ2);
						}
		    	} else {
						// V flip only
						pspDrawClippedTile16_order (Tile + t2 + (Quot & 1),Xt,Yt, 0, Count, VirtAlign, Lines,realZ2);
		    	}
				}
	    }
		}
  }
	//render
	if (vertices_ptr[current_bitshift]-vertices[current_bitshift]) {  
  	
  	sceGuTexImage(0,512,512,512,tile_texture[current_bitshift]);  	
  	sceGuDrawArray(GU_SPRITES,GU_TEXTURE_16BIT|GU_VERTEX_16BIT|GU_TRANSFORM_2D,(vertices_ptr[current_bitshift]-vertices[current_bitshift]),0,vertices[current_bitshift]);
	}

}


	
	
static void pspClearLines (int starty, int endy, int flags) {
	if (!ge_list_reserve(0)) return;
	sceGuScissor(0,starty,256,endy+1);
	sceGuClear(flags);
}

// Clears the colour window of a segment.
static void pspClearWindow (int segment, int sub, int starty, int endy, int flags) {
	struct ClipDataPSP clip;

	S9xRasterGetClip(segment,sub,5,&clip);
	if (!clip.Count) {
		pspClearLines(starty,endy,flags);
		return;
	}
	if (!ge_list_reserve(0)) return;
	for (int c=0;c<clip.Count;c++)
		if (clip.Left [c]<clip.Right [c]) {
			sceGuScissor(clip.Left [c],starty,clip.Right [c],endy+1);
			sceGuClear(flags);
		}
}

// All segments of the pass, and the lines they cover.
static int band_starty,band_endy;

// First segment after "first" that has other colours for the layer, up to "end".
static int pspPaletteRun (int first, int end, int layer) {
	int palette=RasterSegments [first].Palette;
	if (RasterSegments [end-1].Palette==palette) return end;

	int colour=0,count=256;
	if (layer==4) colour=count=128;
	else if (PPUPack.PPU.BGMode!=7) {
		int depth=Depths [PPUPack.PPU.BGMode][layer];
		if (depth==TILE_2BIT) {
			count=32;
			if (PPUPack.PPU.BGMode==0) colour=layer*32;
		} else if (depth==TILE_4BIT) count=128;
	}
	for (int i=first+1;i<end;i++)
		if (!S9xRasterSamePalette(palette,RasterSegments [i].Palette,colour,colour+count-1)) return i;
	return end;
}

// Points the renderer at the next run of lines on which the layer has the same
// window and palette. Restores the whole pass when there are no more.
static bool pspNextLayerRun (int *segment, int sub, int layer) {
	static struct ClipDataPSP clip;

	while (*segment<RasterSegmentCount) {
		int first=*segment;

		*segment=S9xRasterClipRun(first,sub,layer);
		if (S9xRasterNothingVisible(first,sub,layer)) continue;
		*segment=pspPaletteRun(first,*segment,layer);
		run_palette=RasterSegments [first].Palette;

		S9xRasterGetClip(first,sub,layer,&clip);
		GPUPack.GFX.pCurrentClip=&clip;
		GPUPack.GFX.StartY=RasterSegments [first].StartY;
		GPUPack.GFX.EndY=RasterSegments [*segment-1].EndY;
		sceGuScissor(0,GPUPack.GFX.StartY,256,GPUPack.GFX.EndY+1);
		return true;
	}
	GPUPack.GFX.StartY=band_starty;
	GPUPack.GFX.EndY=band_endy;
	sceGuScissor(0,band_starty,256,band_endy+1);
	return false;
}

#define FOR_LAYER_RUNS(sub,layer) \
	for (int segment=0;pspNextLayerRun(&segment,sub,layer);)

//drawmode is : 0 => everything (for sub & main when no transp)
//     					1 => only what's added/subbed (for main)
//							2 => only what's not added/subbed (for main)
void pspRenderScreen (uint8 *Screen, bool8 sub, uint8 D, uint8 drawmode)
{	
#define TO_DRAW(a) \
	( (drawmode==0) || \
	    		 ((drawmode==1)&&SUB_OR_ADD(a)) ||\
	    		 ((drawmode==2)&&(!SUB_OR_ADD(a))) \
	    	 )	
	    	 
#define DRAW_BG(bg,Z1,Z2) \
	if (On [bg] && TO_DRAW(bg)) \
		FOR_LAYER_RUNS(sub,bg) pspDrawBackground (PPUPack.PPU.BGMode, bg, Z1, Z2);

	bool8 On [5];

	GPUPack.GFX.S = Screen;
	for (int i=0;i<5;i++) On [i] = sub ? ON_SUB (i) : ON_MAIN (i);

	// Sprites that take no part in blending are still needed in the first pass
	// of modes 2-7, to hide the backgrounds behind them.
	if (On [4] && (PPUPack.PPU.BGMode > 1 || drawmode != 1 || SUB_OR_ADD(4)))
		FOR_LAYER_RUNS(sub,4) {
			if (os9x_fastsprite && PPUPack.PPU.BGMode != 7) pspDrawFASTOBJS (!sub, D,drawmode);
			else pspDrawOBJS (!sub, D,drawmode);
		}

	if (PPUPack.PPU.BGMode <= 1) {
		DRAW_BG(0, D + 10, D + 14)
		DRAW_BG(1, D + 9, D + 13)
		DRAW_BG(2, D + 3, (ROM_GLOBAL [0x2105] & 8) == 0 ? D + 6 : D + 17)
		if (PPUPack.PPU.BGMode == 0) DRAW_BG(3, D + 2, D + 5)
	} else if (PPUPack.PPU.BGMode != 7) {
		DRAW_BG(0, D + 5, D + 13)
		if (PPUPack.PPU.BGMode != 6) DRAW_BG(1, D + 2, D + 9)
	} else {
		if (On [0] && TO_DRAW(0))
			pspDrawMode7 (sub, 0, D);
		// EXTBG: the same pixels again as BG2, with bit 7 as the priority.
		if ((ROM_GLOBAL [0x2133] & 0x40) && On [1] && TO_DRAW(1))
			pspDrawMode7 (sub, 1, D);
	}
#undef DRAW_BG
#undef TO_DRAW
}

// Offsets in VRAM of the 256x256 render targets.
#define SUB_TARGET   (512*272*2*2+256*240*2+0*256*256*2)
#define MAIN_TARGET  (512*272*2*2+256*240*2+1*256*256*2)
#define FINAL_TARGET (512*272*2*2+256*240*2+2*256*256*2)

#define GU_COLOUR_BITS ((0x1F<<3)|(0x1F<<11)|(0x1F<<19))

static inline u32 pspColour32 (u16 col) {
	return ((col&31)<<3)|(((col>>5)&31)<<11)|(((col>>10)&31)<<19);
}

// Draws lines of the current 256x256 texture at the same position.
static void pspCopyLines (int starty, int endy, int z) {
	if (!ge_list_reserve(0)) return;
	struct Vertex *v=(struct Vertex*)sceGuGetMemory(4*2*sizeof(struct Vertex));
	for (int i=0;i<4;i++) {
		v[i*2].u=v[i*2].x=i*64;        v[i*2].v=v[i*2].y=starty;       v[i*2].z=z;
		v[i*2+1].u=v[i*2+1].x=i*64+64; v[i*2+1].v=v[i*2+1].y=endy+1;   v[i*2+1].z=z;
	}
	sceGuDrawArray(GU_SPRITES,GU_TEXTURE_16BIT|GU_VERTEX_16BIT|GU_TRANSFORM_2D,4*2,0,v);
}

#define SAME_BACKDROP   1
#define SAME_FIXED      2
#define SAME_MAINWINDOW 4
#define SAME_SUBWINDOW  8

// First segment after "first" that differs from it in one of these properties.
static int pspSegmentRun (int first, int what) {
	const struct RasterSegment *a=&RasterSegments [first];
	int end=RasterSegmentCount;

	for (int i=first+1;i<end;i++) {
		const struct RasterSegment *b=&RasterSegments [i];
		if ((what&SAME_BACKDROP) && a->Backdrop!=b->Backdrop) return i;
		if ((what&SAME_FIXED) && a->Fixed!=b->Fixed) return i;
		if (a->Clip==b->Clip) continue;
		if ((what&SAME_MAINWINDOW) && !S9xRasterSameClip(first,i,0,5)) return i;
		if ((what&SAME_SUBWINDOW) && !S9xRasterSameClip(first,i,1,5)) return i;
	}
	return end;
}

#define FOR_SEGMENT_RUNS(what) \
	for (int first=0,next;first<RasterSegmentCount && (next=pspSegmentRun(first,what),true);first=next)

static bool pspColourMathVisible () {
	for (int i=0;i<RasterSegmentCount;i++)
		if (!S9xRasterNothingVisible(i,1,5)) return true;
	return false;
}

// Blends the subscreen or fixed colour, drawn in SUB_TARGET, over the lines.
static void pspBlendLines (int segment, int starty, int endy, bool twopass) {
	const struct RasterSegment *seg=&RasterSegments [segment];
	struct ClipDataPSP subclip;
	const u32 fixed=pspColour32(seg->Fixed);
	const int z=SUB_OR_ADD(5) ? 0 : 1; //the backdrop has depth 1
	const int op=(add_sub_mode<=3) ? 2 : 0; //subtract or add
	const u32 factor=(add_sub_mode==3 || add_sub_mode==6) ? 0xffffff : 0x7f7f7f;

	if (S9xRasterNothingVisible(segment,1,5) || !ge_list_reserve(0)) return;
	S9xRasterGetClip(segment,1,5,&subclip);

	// Without a colour window, and with a blended backdrop, everything is
	// blended. Otherwise the depth from the main screen says what is.
	if (S9xRasterAllVisible(segment,0,5) && SUB_OR_ADD(5)) sceGuDisable(GU_DEPTH_TEST);
	else sceGuEnable(GU_DEPTH_TEST);

	if (twopass) {
		// Halving does not apply where only the fixed colour is blended.
		sceGuBlendFunc(op,GU_FIX,GU_FIX,0xffffff,0xffffff);
		sceGuColorFunc(GU_EQUAL,fixed,GU_COLOUR_BITS);
		pspCopyLines(starty,endy,z);
		sceGuColorFunc(GU_NOTEQUAL,fixed,GU_COLOUR_BITS);
	}
	sceGuBlendFunc(op,GU_FIX,GU_FIX,factor,factor);

	if (!subclip.Count) {
		pspCopyLines(starty,endy,z);
		return;
	}
	for (int c=0;c<subclip.Count;c++)
		if (subclip.Left [c]<subclip.Right [c]) {
			sceGuScissor(subclip.Left [c],starty,subclip.Right [c],endy+1);
			pspCopyLines(starty,endy,z);
		}
	sceGuScissor(0,band_starty,256,band_endy+1);
}

static void pspRenderBlended () {
	const bool twopass=(add_sub_mode==1)||(add_sub_mode==4);
	const bool fixaddsub=(add_sub_mode==2)||(add_sub_mode==5);

	rendering_beware_fix16=twopass||fixaddsub;
	for (int i=0;i<RasterSegmentCount;i++)
		key_colours [RasterSegments [i].Fixed>>3]|=1<<(RasterSegments [i].Fixed&7);

	initRendering();

	// Subscreen
	sceGuDrawBufferList(GU_PSM_5551,(void*)SUB_TARGET,256);
	sceGuTexMode(GU_PSM_T8,0,0,0); //8bit texture

	sceGuClearDepth(0);
	pspClearLines(band_starty,band_endy,GU_DEPTH_BUFFER_BIT);

	FOR_SEGMENT_RUNS(SAME_FIXED|SAME_SUBWINDOW) {
		const struct RasterSegment *seg=&RasterSegments [first];
		int endy=RasterSegments [next-1].EndY;

		if (!S9xRasterAllVisible(first,1,5)) {
			// Nothing is blended outside the window: use black there, or
			// almost black if that is what the colour test looks for.
			sceGuClearColor((twopass && seg->Fixed==0) ? 1<<19 : 0);
			pspClearLines(seg->StartY,endy,GU_COLOR_BUFFER_BIT);
		}
		sceGuClearColor(pspColour32(seg->Fixed));
		pspClearWindow(first,1,seg->StartY,endy,GU_COLOR_BUFFER_BIT);
	}
	sceGuScissor(0,band_starty,256,band_endy+1);

	if (ANYTHING_ON_SUB) pspRenderScreen (GPUPack.GFX.SubScreen, true, SUB_SCREEN_DEPTH,0);

	// Main screen, blended layers
	sceGuDrawBufferList(GU_PSM_5551,(void*)MAIN_TARGET,256);

	bool windowed=false;
	FOR_SEGMENT_RUNS(SAME_BACKDROP|SAME_MAINWINDOW) {
		const struct RasterSegment *seg=&RasterSegments [first];
		int endy=RasterSegments [next-1].EndY;

		if (!S9xRasterAllVisible(first,0,5)) {
			windowed=true;
			sceGuClearColor(0);
			pspClearLines(seg->StartY,endy,GU_COLOR_BUFFER_BIT);
		}
		sceGuClearColor(pspColour32(seg->Backdrop));
		pspClearWindow(first,0,seg->StartY,endy,GU_COLOR_BUFFER_BIT);
	}
	sceGuScissor(0,band_starty,256,band_endy+1);

	if (windowed && ANYTHING_ON_SUB) {
		// The depth buffer still has the subscreen: copy its pixels to where
		// the main screen is black.
		sceGuTexMode(GU_PSM_5551,0,0,0); //16bit texture
		sceGuDisable(GU_ALPHA_TEST);
		sceGuDepthFunc(GU_LESS);
		sceGuDepthMask(GU_TRUE);
		sceGuTexImage(0,256,256,256,(void*)(0x44000000+SUB_TARGET));
		FOR_SEGMENT_RUNS(SAME_MAINWINDOW)
			if (!S9xRasterAllVisible(first,0,5))
				pspCopyLines(RasterSegments [first].StartY,RasterSegments [next-1].EndY,0);
		sceGuEnable(GU_ALPHA_TEST);
		sceGuDepthFunc(GU_GREATER);
		sceGuDepthMask(GU_FALSE);
		sceGuTexMode(GU_PSM_T8,0,0,0); //8bit texture
	}

	// Depth 0 outside the colour window keeps it from being blended.
	if (windowed) {
		sceGuClearDepth(0);
		pspClearLines(band_starty,band_endy,GU_DEPTH_BUFFER_BIT);
	}
	sceGuClearDepth(1);
	FOR_SEGMENT_RUNS(SAME_MAINWINDOW)
		pspClearWindow(first,0,
			RasterSegments [first].StartY,RasterSegments [next-1].EndY,GU_DEPTH_BUFFER_BIT);
	sceGuScissor(0,band_starty,256,band_endy+1);

	pspRenderScreen (GPUPack.GFX.Screen, false, SUB_SCREEN_DEPTH,1);

	// Final screen: the main screen, then the subscreen blended over it
	sceGuDrawBufferList(GU_PSM_5551,(void*)FINAL_TARGET,256);
	sceGuTexMode(GU_PSM_5551,0,0,0); //16bit texture
	sceGuTexImage(0,256,256,256,(void*)(0x44000000+MAIN_TARGET));
	sceGuDisable(GU_DEPTH_TEST);
	sceGuDisable(GU_ALPHA_TEST);
	pspCopyLines(band_starty,band_endy,0);

	sceGuTexImage(0,256,256,256,(void*)(0x44000000+SUB_TARGET));
	sceGuDepthFunc(GU_LESS);
	sceGuDepthMask(GU_TRUE);
	sceGuEnable(GU_BLEND);
	if (twopass||fixaddsub) sceGuEnable(GU_COLOR_TEST);
	if (fixaddsub) sceGuColorFunc(GU_NOTEQUAL,0,0xFFFFFF);

	FOR_SEGMENT_RUNS(SAME_FIXED|SAME_MAINWINDOW|SAME_SUBWINDOW)
		pspBlendLines(first,RasterSegments [first].StartY,RasterSegments [next-1].EndY,twopass);

	sceGuDisable(GU_BLEND);
	if (twopass||fixaddsub) sceGuDisable(GU_COLOR_TEST);
	sceGuTexMode(GU_PSM_T8,0,0,0); //8bit texture
	sceGuEnable(GU_ALPHA_TEST);
	sceGuEnable(GU_DEPTH_TEST);
	sceGuDepthFunc(GU_GREATER);
	sceGuDepthMask(GU_FALSE);

	// Main screen, layers that are not blended
	rendering_beware_fix16=0;
	pspRenderScreen (GPUPack.GFX.Screen, false,SUB_SCREEN_DEPTH,2);

	endRendering();

	for (int i=0;i<RasterSegmentCount;i++)
		key_colours [RasterSegments [i].Fixed>>3]=0;
}

static void pspRenderPlain () {
	rendering_beware_fix16=0;
	initRendering();

	sceGuDrawBufferList(GU_PSM_5551,(void*)FINAL_TARGET,256);
	sceGuTexMode(GU_PSM_T8,0,0,0); //8bit texture

	sceGuClearDepth(0);
	pspClearLines(band_starty,band_endy,GU_DEPTH_BUFFER_BIT);

	FOR_SEGMENT_RUNS(SAME_BACKDROP|SAME_MAINWINDOW) {
		const struct RasterSegment *seg=&RasterSegments [first];
		int endy=RasterSegments [next-1].EndY;

		if (!S9xRasterAllVisible(first,0,5)) {
			sceGuClearColor(0);
			pspClearLines(seg->StartY,endy,GU_COLOR_BUFFER_BIT);
		}
		sceGuClearColor(pspColour32(seg->Backdrop));
		pspClearWindow(first,0,seg->StartY,endy,GU_COLOR_BUFFER_BIT);
	}
	sceGuScissor(0,band_starty,256,band_endy+1);

	if (os9x_easy) {
		pspRenderScreen (GPUPack.GFX.Screen, true, SUB_SCREEN_DEPTH,0);
		pspRenderScreen (GPUPack.GFX.Screen, false, MAIN_SCREEN_DEPTH,0);
	} else {
		pspRenderScreen (GPUPack.GFX.Screen, false, SUB_SCREEN_DEPTH,0);
	}

	endRendering();
}

extern "C" void psp_log_boot_stage(const char *stage);

// Draws RasterSegments, which cover GPUPack.GFX.StartY to EndY.
void pspS9xUpdateScreen (){
	static bool logged_psp = false;

	if (RasterSegmentCount==0) return;

	render_timestamp++;
	band_starty=RasterSegments [0].StartY;
	band_endy=RasterSegments [RasterSegmentCount-1].EndY;
	GPUPack.GFX.StartY=band_starty;
	GPUPack.GFX.EndY=band_endy;

	tile_update_cache();

	if (GPUPack.GFX.Pseudo)	{
		GPUPack.GFX.r2131 = 0x5f;
		GPUPack.GFX.r212d = (ROM_GLOBAL [0x212c] ^ ROM_GLOBAL [0x212d]) & 15;
		GPUPack.GFX.r212c &= ~GPUPack.GFX.r212d;
		GPUPack.GFX.r2130 |= 2;
	}

	if (!os9x_easy && ADD_OR_SUB_ON_ANYTHING && pspColourMathVisible()) {
		if (!logged_psp) psp_log_boot_stage("Psp_Transp_Init\n");
		pspSelectAddSubMode ();
		pspRenderBlended ();
		if (!logged_psp) psp_log_boot_stage("Psp_Transp_Done\n");
	} else {
		if (!logged_psp) psp_log_boot_stage("Psp_NoTransp_Init\n");
		pspRenderPlain ();
		if (!logged_psp) psp_log_boot_stage("Psp_NoTransp_Done\n");
	}
	logged_psp = true;
}

// Forced blanking: GPUPack.GFX.StartY to EndY are black.
void pspS9xBlankScreen () {
	ge_list_begin(render_timestamp);
	sceGuDrawBufferList(GU_PSM_5551,(void*)FINAL_TARGET,256);
	sceGuClearColor(0);
	pspClearLines(GPUPack.GFX.StartY,GPUPack.GFX.EndY,GU_COLOR_BUFFER_BIT);
	endRendering();
}
#if 1
void pspDrawBackgroundOffset (uint32 BGMode, uint32 bg, uint8 Z1, uint8 Z2)
{
    CHECK_SOUND();

    uint32 Tile;
    uint16 *SC0;
    uint16 *SC1;
    uint16 *SC2;
    uint16 *SC3;
    uint16 *BPS0;
    uint16 *BPS1;
    uint16 *BPS2;
    uint16 *BPS3;
    //uint32 Width;


	pspSelectPalette(GPUPack.BG.DirectColourMode);
  
  //bg is 32x30 tile but needs more in case of clipping or scroll changing every line
	int num_vert=(GPUPack.GFX.EndY-GPUPack.GFX.StartY+1)*TILES_PER_LINE;			
  if (!(vertices[current_bitshift]=(struct Vertex*)ge_list_memory(num_vert*2* sizeof(struct Vertex)))){
  	debug_log("not enough vertices!");
  	return;
  }
	vertices_ptr[current_bitshift]=vertices[current_bitshift];
	vertices_end[current_bitshift]=vertices_ptr[current_bitshift]+num_vert*2;
		
/********************************************************/
/********************************************************/


    int VOffsetOffset = BGMode == 4 ? 0 : 32;
    uint8 depths [2] = {Z1, Z2};

    GPUPack.BG.StartPalette = 0;

    BPS0 = (uint16 *) &VRAM[PPUPack.PPU.BG[2].SCBase << 1];

    if (PPUPack.PPU.BG[2].SCSize & 1)
	BPS1 = BPS0 + 1024;
    else
	BPS1 = BPS0;

    if (PPUPack.PPU.BG[2].SCSize & 2)
	BPS2 = BPS1 + 1024;
    else
	BPS2 = BPS0;

    if (PPUPack.PPU.BG[2].SCSize & 1)
	BPS3 = BPS2 + 1024;
    else
	BPS3 = BPS2;

    SC0 = (uint16 *) &VRAM[PPUPack.PPU.BG[bg].SCBase << 1];

    if (PPUPack.PPU.BG[bg].SCSize & 1)
	SC1 = SC0 + 1024;
    else
	SC1 = SC0;

	if((SC1-(unsigned short*)VRAM)>0x10000)
		SC1-=0x10000;


    if (PPUPack.PPU.BG[bg].SCSize & 2)
	SC2 = SC1 + 1024;
    else
	SC2 = SC0;

	if((SC2-(unsigned short*)VRAM)>0x10000)
		SC2-=0x10000;


    if (PPUPack.PPU.BG[bg].SCSize & 1)
	SC3 = SC2 + 1024;
    else
	SC3 = SC2;

	if((SC3-(unsigned short*)VRAM)>0x10000)
		SC3-=0x10000;


    //static const int Lines = 1;
    int OffsetMask;
    int OffsetShift;
    int OffsetEnableMask = 1 << (bg + 13);

    if (GPUPack.BG.TileSize == 16)
    {
	OffsetMask = 0x3ff;
	OffsetShift = 4;
    }
    else
    {
	OffsetMask = 0x1ff;
	OffsetShift = 3;
    }

// Optimized version of the offset per tile renderer
// Based on snes9x_3DS by bubble2k16 
	
    for (uint32 OY = GPUPack.GFX.StartY; OY <= GPUPack.GFX.EndY; )
    {	
		// Do a check to find out how many scanlines
		// that the BGnVOFS, BGnHOFS, BG2VOFS, BG2HOS
		// remains constant
		
		int TotalLines = 1;
		for (; TotalLines < PPUPack.PPU.ScreenHeight - 1; TotalLines++)
		{
			uint32 y = OY + TotalLines - 1;
			if (y >= GPUPack.GFX.EndY)
				break;
			if (!(LineData [y].BG[bg].VOffset == LineData [y + 1].BG[bg].VOffset &&
				LineData [y].BG[bg].HOffset == LineData [y + 1].BG[bg].HOffset &&
				LineData [y].BG[2].VOffset == LineData [y + 1].BG[2].VOffset && 
				LineData [y].BG[2].HOffset == LineData [y + 1].BG[2].HOffset))
				break;
		}
		
		// For those lines, draw the tiles column by column 
		// (from the left to the right of the screen)
		//
		for (uint32 Left = 0; Left <= 256; Left += 8)
		{
			for (uint32 Y = OY; Y < OY + TotalLines; )
			{
				uint32 VOff = LineData [Y].BG[2].VOffset - 1;
				//uint32 VOff = LineData [Y].BG[2].VOffset;
				uint32 HOff = LineData [Y].BG[2].HOffset;

				int VirtAlign;
				int ScreenLine = VOff >> 3;
				int t1;
				int t2;
				uint16 *s0;
				uint16 *s1;
				uint16 *s2;

				if (ScreenLine & 0x20)
					s1 = BPS2, s2 = BPS3;
				else
					s1 = BPS0, s2 = BPS1;

				s1 += (ScreenLine & 0x1f) << 5;
				s2 += (ScreenLine & 0x1f) << 5;

				if(BGMode != 4)
				{
					if((ScreenLine & 0x1f) == 0x1f)
					{
						if(ScreenLine & 0x20)
							VOffsetOffset = BPS0 - BPS2 - 0x1f*32;
						else
							VOffsetOffset = BPS2 - BPS0 - 0x1f*32;
					}
					else
					{
						VOffsetOffset = 32;
					}
				}
					
				uint32 VOffset;
				uint32 HOffset;
				//added:
				uint32 LineHOffset=LineData [Y].BG[bg].HOffset;

				uint32 Offset;
				uint32 HPos;
				uint32 Quot;
				uint16 *t;
				uint32 Quot2;
				uint32 VCellOffset;
				uint32 HCellOffset;
				uint16 *b1;
				uint16 *b2;
				uint32 Lines;

				bool8 left_hand_edge = (Left == 0);
								
				if (left_hand_edge)
				{
					// The SNES offset-per-tile background mode has a
					// hardware limitation that the offsets cannot be set
					// for the tile at the left-hand edge of the screen.
					VOffset = LineData [Y].BG[bg].VOffset;

					//MKendora; use temp var to reduce memory accesses
					//HOffset = LineData [Y].BG[bg].HOffset;

					HOffset = LineHOffset;
					//End MK

					left_hand_edge = FALSE;
				}
				else
				{
					// All subsequent offset tile data is shifted left by one,
					// hence the - 1 below.

					Quot2 = ((HOff + Left - 1) & OffsetMask) >> 3;

					if (Quot2 > 31)
						s0 = s2 + (Quot2 & 0x1f);
					else
						s0 = s1 + Quot2;

					HCellOffset = READ_2BYTES (s0);

					if (BGMode == 4)
					{
						VOffset = LineData [Y].BG[bg].VOffset;

						//MKendora another mem access hack
						//HOffset = LineData [Y].BG[bg].HOffset;
						HOffset=LineHOffset;
						//end MK

						if ((HCellOffset & OffsetEnableMask))
						{
							if (HCellOffset & 0x8000)
							VOffset = HCellOffset + 1;
							else
							HOffset = HCellOffset;
						}
					}				
					else
					{
						VCellOffset = READ_2BYTES (s0 + VOffsetOffset);
						if ((VCellOffset & OffsetEnableMask))
							VOffset = VCellOffset + 1;
						else
							VOffset = LineData [Y].BG[bg].VOffset;

						//MKendora Strike Gunner fix
						if ((HCellOffset & OffsetEnableMask))
						{
							//HOffset= HCellOffset;

							HOffset = (HCellOffset & ~7)|(LineHOffset&7);
							//HOffset |= LineData [Y].BG[bg].HOffset&7;
						}
						else
							HOffset=LineHOffset;
							//HOffset = LineData [Y].BG[bg].HOffset -
							//Settings.StrikeGunnerOffsetHack;
							//HOffset &= (~7);
							//end MK
					}
				}
				VirtAlign = ((Y + VOffset) & 7) << 3;
				Lines = 8 - (VirtAlign >> 3);
												
				if (Y + Lines >= OY + TotalLines)
					Lines = OY + TotalLines - Y;
				ScreenLine = (VOffset + Y) >> OffsetShift;

				if (((VOffset + Y) & 15) > 7)
				{
					t1 = 16;
					t2 = 0;
				}
				else
				{
					t1 = 0;
					t2 = 16;
				}

				if (ScreenLine & 0x20)
					b1 = SC2, b2 = SC3;
				else
					b1 = SC0, b2 = SC1;

				b1 += (ScreenLine & 0x1f) << 5;
				b2 += (ScreenLine & 0x1f) << 5;

				HPos = (HOffset + Left) & OffsetMask;

				Quot = HPos >> 3;

				if (GPUPack.BG.TileSize == 8)
				{
					if (Quot > 31)
					t = b2 + (Quot & 0x1f);
					else
					t = b1 + Quot;
				}
				else
				{
					if (Quot > 63)
					t = b2 + ((Quot >> 1) & 0x1f);
					else
					t = b1 + (Quot >> 1);
				}

				Offset = HPos & 7;

				int sX = Left - Offset;
				
				// Don't display anything beyond the right edge.
				if (sX >= 256)
					break;
				
				Tile = READ_2BYTES(t);
				
				GPUPack.GFX.Z1 = GPUPack.GFX.Z2 = depths [(Tile & 0x2000) >> 13];
				short realZ2=(short)GPUPack.GFX.Z2;	
				
				if (GPUPack.BG.TileSize == 8)
					
					pspDrawTile16_order (Tile,sX,Y, VirtAlign>>3, Lines,realZ2);
					
				else
				{
					if (!(Tile & (V_FLIP | H_FLIP)))
					{
						// Normal, unflipped
						pspDrawTile16_order (Tile + t1 + (Quot & 1),sX,Y, VirtAlign>>3, Lines,realZ2);
					} else if (Tile & H_FLIP) 
						{
							if (Tile & V_FLIP) 
							{
								// H & V flip
								pspDrawTile16_order (Tile + t2 + 1 - (Quot & 1),sX,Y, VirtAlign>>3, Lines,realZ2);
							} else
							{
								// H flip only
								pspDrawTile16_order (Tile + t1 + 1 - (Quot & 1),sX,Y, VirtAlign>>3, Lines,realZ2);
							}
						} else 
						{
							// V flip only
							pspDrawTile16_order (Tile + t2 + (Quot & 1),sX,Y, VirtAlign>>3, Lines,realZ2);
						}
				}
				// Proceed to the tile below, in the same column.
				Y += Lines;
			}
		}
		OY += TotalLines;
	}
	
	//render
	if (vertices_ptr[current_bitshift]-vertices[current_bitshift]) {  
  	sceGuTexImage(0,512,512,512,tile_texture[current_bitshift]);  	
  	sceGuDrawArray(GU_SPRITES,GU_TEXTURE_16BIT|GU_VERTEX_16BIT|GU_TRANSFORM_2D,(vertices_ptr[current_bitshift]-vertices[current_bitshift]),0,vertices[current_bitshift]);
	}
}
#endif

// BG1 and BG2 normally share one converted buffer. They only differ when the
// mosaic is enabled for one of them, and the GE may still be reading the first.
// It may also still be drawing the previous frame, but never the one before.
static uint8 __attribute__((aligned(64))) m7_buffers [2][2][M7_BUF_WIDTH * SNES_HEIGHT_EXTENDED];
static struct M7LineKey m7_keys [2][2][SNES_HEIGHT_EXTENDED];
static int m7_timestamps [2][2] = { { -1, -1 }, { -1, -1 } };

// Loads a CLUT made from colors[i & 127] for the entries whose index matches
// (i & mask) == value; the rest, and colour 0, are transparent.
static void pspLoadMode7Clut (const uint16 *colors, int index_mask, int mask, int value)
{
	// 16-byte aligned, uncached, and private to this draw: the GE is already
	// running the list, so the shared CLUT must not be rewritten under it.
	u16 *c = (u16*)ge_list_memory(256*2+16);
	if (!c) return;
	c = (u16*)(((u32)c+15)&~15);

	for (int i=0;i<256;i++) {
		int index=i&index_mask;
		u16 col=colors[index];
		if (rendering_beware_fix16) col=pspAvoidKeyColour(col);
		if (!index || (i&mask)!=value) col|=0x8000;
		c[i]=col;
	}
	sceGuClutLoad(256/16,c);
}

static void pspDrawMode7Sprites (int bg, int z)
{
	int starty=GPUPack.GFX.StartY;
	int endy=GPUPack.GFX.EndY+1;
	int count=GPUPack.GFX.pCurrentClip->Count;
	int clips=count ? count : 1;
	const int SLICE_SIZE=64; //fits the GE texture cache

	struct Vertex *v=(struct Vertex*)ge_list_memory(clips*(256/SLICE_SIZE+1)*2*sizeof(struct Vertex));
	if (!v) return;
	struct Vertex *p=v;

	for (int c=0;c<clips;c++) {
		int left=count ? GPUPack.GFX.pCurrentClip->Left [c] : 0;
		int right=count ? GPUPack.GFX.pCurrentClip->Right [c] : 256;

		while (left<right) {
			int next=(left&~(SLICE_SIZE-1))+SLICE_SIZE;
			if (next>right) next=right;
			p[0].u=left; p[0].v=starty; p[0].x=left; p[0].y=starty; p[0].z=z;
			p[1].u=next; p[1].v=endy;   p[1].x=next; p[1].y=endy;   p[1].z=z;
			p+=2;
			left=next;
		}
	}
	if (p!=v)
		sceGuDrawArray(GU_SPRITES,GU_TEXTURE_16BIT|GU_VERTEX_16BIT|GU_TRANSFORM_2D,p-v,0,v);
}

static void pspDrawMode7 (bool8 sub, int bg, uint8 D)
{
	struct M7Params params;
	bool mosaic=PPUPack.PPU.BGMosaic [bg] && PPUPack.PPU.Mosaic > 1;

	params.StartY=GPUPack.GFX.StartY;
	params.EndY=GPUPack.GFX.EndY;
	params.HMosaic=mosaic ? PPUPack.PPU.Mosaic : 1;
	params.VMosaic=(mosaic && PPUPack.PPU.BGMosaic [0]) ? PPUPack.PPU.Mosaic : 1;
	params.MosaicStart=PPUPack.PPU.MosaicStart;
	params.HFlip=PPUPack.PPU.Mode7HFlip;
	params.VFlip=PPUPack.PPU.Mode7VFlip;
	params.Repeat=PPUPack.PPU.Mode7Repeat;

	// render_timestamp changes on every pspS9xUpdateScreen, and nothing above
	// can change within one, so the sub and main passes share the conversion.
	int n=(bg==1 && !PPUPack.PPU.BGMosaic [0] != !PPUPack.PPU.BGMosaic [1] && PPUPack.PPU.Mosaic > 1) ? 1 : 0;
	uint8 *m7_buffer=m7_buffers [ge_frame&1][n];
	int *timestamp=&m7_timestamps [ge_frame&1][n];
	if (*timestamp!=render_timestamp) {
		*timestamp=render_timestamp;
		int first,last;
		int lines=m7_convert (m7_buffer, m7_keys [ge_frame&1][n], VRAM, tile_mode7_generation,
			LineMatrixData, &params, &first, &last);
		if (lines)
			sceKernelDcacheWritebackRange (m7_buffer+first*M7_BUF_WIDTH,lines*M7_BUF_WIDTH);
	}

	sceGuTexImage(0,256,256,M7_BUF_WIDTH,m7_buffer);
	sceGuTexFlush();

	// Depths as in the software renderer; sprites are at 4, 8, 12 and 16.
	if (bg==1) {
		for (int priority=0;priority<2;priority++) {
			int loaded=PALETTE_OTHER;
			FOR_LAYER_RUNS(sub,bg) {
				if (loaded!=run_palette)
					pspLoadMode7Clut (S9xRasterPalette(run_palette),0x7f,0x80,priority*0x80);
				loaded=run_palette;
				pspDrawMode7Sprites (bg,D+3+priority*8);
			}
		}
	} else if (GPUPack.GFX.r2130 & 1) {
		if (IPPU.DirectColourMapsNeedRebuild) S9xBuildDirectColourMaps ();
		pspLoadMode7Clut (DirectColourMaps [0],0xff,0,0);
		FOR_LAYER_RUNS(sub,bg) pspDrawMode7Sprites (bg,D+7);
	} else {
		FOR_LAYER_RUNS(sub,bg) {
			pspSelectPalette(false);
			pspDrawMode7Sprites (bg,D+7);
		}
		return;
	}
	last_palette=PALETTE_OTHER;
}
