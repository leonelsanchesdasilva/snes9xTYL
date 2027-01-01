//#define DEBUG_TILE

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
#include "display.h"
#include "gfx.h"
#include "tile_psp.h"
#include "psp/ge_queue.h"

#define VRAM Memory.VRAM

//extern s32 realZ1,realZ2;
extern int render_timestamp;

//extern int hires_offset,hires_offsetV;
//extern int hires_offset2,hires_offsetV2;

tile_cache_t tile_cache_data[3][TILE_CACHE_SIZE];
tile_cache_t *tile_cache_ptr[3][TILE_HASH_SIZE];
//u32 tile_cached_line[3][TILE_HASH_SIZE];
// Tiles are reused in the order they were freed, so that the GE is normally
// done with them. "used" stays valid while a tile is free.
tile_cache_t *tile_cache_first_free[3];
static tile_cache_t *tile_cache_last_free[3];
u32 tile_cached[3];
u32 tile_cache_reset;
u32 tile_mode7_generation=1;
u8 *tile_texture[3];  
//multiple textures, one for each tile colour mode => 2bits/pix, 4bits, 8bits
//each one is 512x512 => 64x64 tiles = 4096 tiles/texture


extern struct Vertex *vertices[3];
extern struct Vertex *vertices_ptr[3];
extern struct Vertex *vertices_end[3];
extern struct VertexCol *_verticesCol;
extern struct VertexCol *_verticesCol_ptr;
extern struct VertexCol *_verticesCol_end;
extern int current_bitshift;



extern bool8 TileFlagsStale;

void tile_askforreset() {
	tile_cache_reset=1;
}

// add a list of tiles to the end of the free ones
static inline void tile_free(int cache_num,tile_cache_t *first,tile_cache_t *last) {
	last->next=NULL;
	if (tile_cache_first_free[cache_num]) tile_cache_last_free[cache_num]->next=first;
	else tile_cache_first_free[cache_num]=first;
	tile_cache_last_free[cache_num]=last;
}

// free all the tiles of a hash entry
static inline void tile_free_key(int cache_num,u32 key) {
	tile_cache_t *first=tile_cache_ptr[cache_num][key];
	if (!first) return;

	tile_cache_t *last=first;
	tile_cached[cache_num]--;
	while (last->next) {
		last=last->next;
		tile_cached[cache_num]--;
	}
	tile_free(cache_num,first,last);
	tile_cache_ptr[cache_num][key]=NULL;
}

void tile_update_cache() {
	// A reset means that changes were consumed elsewhere.
	u32 mode7=tile_cache_reset;
	for (int w=0;w<VRAM_CHANGED_WORDS/2;w++) mode7|=VRAMChanged[w];
	if (mode7 && !++tile_mode7_generation) tile_mode7_generation=1;

	if (tile_cache_reset) tile_reset_cache();
	else
	for (int w=0;w<VRAM_CHANGED_WORDS;w++) {
		u32 changed=VRAMChanged[w];
		if (!changed) continue;

		// one bit for each 16, 32 and 64 bytes
		u32 changed4=(changed|(changed>>1))&0x55555555;
		u32 changed8=(changed4|(changed4>>2))&0x11111111;
		u32 key=w<<5;

		for (;changed;changed&=changed-1) tile_free_key(TILE_2BIT,key+__builtin_ctz(changed));
		for (;changed4;changed4&=changed4-1) tile_free_key(TILE_4BIT,(key+__builtin_ctz(changed4))>>1);
		for (;changed8;changed8&=changed8-1) tile_free_key(TILE_8BIT,(key+__builtin_ctz(changed8))>>2);
	}
	memset(VRAMChanged,0,sizeof(VRAMChanged));
	TileFlagsStale=TRUE;
}

// get tile with hashkey=key
// return texture index if found, 0 if not
INLINE tile_cache_t *tile_get_cache(int cache_num,u32 key){
	 tile_cache_t *p=tile_cache_ptr[cache_num][key&TILE_HASH_MASK];
	 for (;;){	 	
	 	if (!p) return NULL;
	 	if (p->key==key) {
	 		p->used=render_timestamp;
	 		return p;
	 	}
	 	p=p->next;
	 }	 
}
// insert a new tile in cache
INLINE tile_cache_t *tile_insert_cache(int cache_num,u32 key){	
	tile_cache_t *p=tile_cache_ptr[cache_num][key&TILE_HASH_MASK];
	tile_cache_t *q;
	//get first free cache entry
	q=tile_cache_first_free[cache_num];		
	if (!q) {//error cache full		
		//debug_log("**tile cache full!");
		return NULL; 
	}
	tile_cached[cache_num]++;
	//tile_cached_line[cache_num][key]++;
	//update first free
	tile_cache_first_free[cache_num]=tile_cache_first_free[cache_num]->next;	
	//the GE may still have to draw what was in its place
	if (q->used-ge_done_pass>0) ge_queue_wait_pass(q->used);
	//update new cached tile data
	q->next=NULL;
	q->key=key;
	q->used=render_timestamp;				
	if (!p) {//insert first	
		tile_cache_ptr[cache_num][key&TILE_HASH_MASK]=q;		
	}else{//insert at end
		for (;;){
			if (p->next) p=p->next;
			else {p->next=q;break;}
		}
	}
	return q;	
}
// clean used cached tile & recount total
void tile_clean_cache(int cache_num,int delay){
	int i;
	tile_cache_t *p,*prev_p;
	int nosupp,tosupp;
		
/*char str[64];		
sprintf(str,"ts : %d",render_timestamp);
pgPrintAllBG(34,32,31<<5,str);*/
	//debug_log("cache clean");
	
	nosupp=0;
	tosupp=0;
	for (i=0;i<TILE_HASH_SIZE;i++){
		prev_p=NULL;		
		p=tile_cache_ptr[cache_num][i];
		while (p) {			
			if ((render_timestamp-p->used)>delay) {
				//delete entry				
				tosupp++;
				tile_cached[cache_num]--;
//				tile_cached_line[cache_num][i]--;
				if (!prev_p) {//free tile in first pos				
					tile_cache_ptr[cache_num][i]=p->next;				
					tile_free(cache_num,p,p);
					p=tile_cache_ptr[cache_num][i];					
				}else{//free tile at n-th pos
					prev_p->next=p->next;
					tile_free(cache_num,p,p);
					p=prev_p->next;					
				}
			} else {
				prev_p=p;
				p=p->next;
				nosupp++;
			}
		}
	}
/*sprintf(str,"ts : %d, %d %d %d",render_timestamp,nosupp,tosupp,tile_cached[cache_num]);
pgPrintAllBG(34,31,31<<5,str);	
	{  char str[64];			
		sprintf(str,"aft:%d",tile_cached[cache_num]);
		debug_log(str);	
	}*/
}

// reset tile cache
extern "C" {
void tile_reset_cache(){
	int i,num;
	for (num=0;num<3;num++) {
		for (i=0;i<TILE_CACHE_SIZE-1;i++){				
			tile_cache_data[num][i].next=&tile_cache_data[num][i+1];
		}		
		tile_cache_data[num][i].next=NULL;
		tile_cache_first_free[num]=&tile_cache_data[num][0];
		tile_cache_last_free[num]=&tile_cache_data[num][i];
				
		tile_cached[num]=0;
		
		for (i=0;i<TILE_HASH_SIZE;i++) tile_cache_ptr[num][i]=NULL;		
	}
	//memset(tile_cache_ptr,0,3*4*TILE_HASH_SIZE);
	//memset(tile_cached_line,0,3*4*TILE_HASH_SIZE);
	
	tile_cache_reset=0;
	debug_log("resetcache");
}

void tile_init_cache(){
	//init cache	
	int i,num;
	for (num=0;num<3;num++) {
		for (i=0;i<TILE_CACHE_SIZE-1;i++){		
			tile_cache_data[num][i].text_idx=i;
			tile_cache_data[num][i].next=&tile_cache_data[num][i+1];
		}	
		tile_cache_data[num][i].text_idx=i;
		tile_cache_data[num][i].next=NULL;
		tile_cache_first_free[num]=&tile_cache_data[num][0];
		tile_cache_last_free[num]=&tile_cache_data[num][i];
		
		tile_cached[num]=0;
		for (i=0;i<TILE_HASH_SIZE;i++) tile_cache_ptr[num][i]=NULL;		
	}
	//memset(tile_cache_ptr,0,3*4*TILE_HASH_SIZE);
	//memset(tile_cached_line,0,3*4*TILE_HASH_SIZE);
	tile_cache_reset=0;
}
}


// Adds the palette offset to the 4 pixels of p that are not transparent. Pixels
// are at most 15 and col is a multiple of 4 repeated in all bytes.
static inline uint32 pspAddPalette (uint32 p, uint32 col)
{
	uint32	opaque = (p + 0x7f7f7f7f) & 0x80808080;		// bit 7 of each opaque pixel
	return p | (col & ((opaque << 1) - (opaque >> 7)));
}

// Hires tiles are drawn at half their width, which only shows the odd pixels.
// Even pixels that are not transparent are moved there.
static inline uint32 pspKeepEvenPixels (uint32 p)
{
	if (p & 0x00ff0000) p = (p & 0x00ffffff) | ((p & 0x00ff0000) << 8);
	if (p & 0x000000ff) p = (p & 0xffff00ff) | ((p & 0x000000ff) << 8);
	return p;
}

// Converts the tile at TileAddr to 8 bits per pixel. Returns false if all of it
// is transparent.
template<int BITS, bool HIRES>
static bool pspConvertPlanes (uint32 *dest, uint32 TileAddr, uint32 col)
{
	typedef uint16 __attribute__((may_alias)) planes_t;

	const uint8	*tp = &VRAM[TileAddr];
	uint32		non_zero = 0;

	col *= 0x01010101;

	for (int line = 0; line < 8; line++, tp += 2, dest += 512 / 4)
	{
		uint32	p1 = 0, p2 = 0;

		for (int plane = 0; plane < BITS / 2; plane++)
		{
			uint32	pix = *(const planes_t *) (tp + plane * 16);

			if (pix)
			{
				p1 |= odd_high[plane][(pix >> 4) & 0xf] | even_high[plane][pix >> 12];
				p2 |= odd_low[plane][pix & 0xf] | even_low[plane][(pix >> 8) & 0xf];
			}
		}

		non_zero |= p1 | p2;

		if (BITS != 8 && (p1 | p2))
		{
			if (HIRES)
			{
				p1 = pspKeepEvenPixels(p1);
				p2 = pspKeepEvenPixels(p2);
			}
			p1 = pspAddPalette(p1, col);
			p2 = pspAddPalette(p2, col);
		}

		dest[0] = p1;
		dest[1] = p2;
	}

	return non_zero != 0;
}

template<bool HIRES>
static bool pspConvertTile (uint8 *pCache, uint32 TileAddr, uint32 col)
{
	switch (GPUPack.BG.BitShift)
	{
		case 8:  return pspConvertPlanes<8, HIRES>((uint32 *) pCache, TileAddr, col);
		case 4:  return pspConvertPlanes<4, HIRES>((uint32 *) pCache, TileAddr, col);
		default: return pspConvertPlanes<2, HIRES>((uint32 *) pCache, TileAddr, col);
	}
}

// Finds the position of a tile in the texture, converting it if it is not in
// the cache. Returns false if there is nothing to draw.
template<bool HIRES>
static inline bool pspFindTile (uint32 Tile, uint32 &u, uint32 &v)
{
	uint32 TileAddr = GPUPack.BG.TileAddress + ((Tile & 0x3ff) << GPUPack.BG.TileShift);
	if (Tile & 0x100) TileAddr += GPUPack.BG.NameSelect;
	TileAddr &= 0xffff;

	uint32 col;
	if (GPUPack.BG.DirectColourMode) col = 0;
	else col = (((Tile >> 10) & GPUPack.BG.PaletteMask) << GPUPack.BG.PaletteShift) + GPUPack.BG.StartPalette;

	const int cache_num = current_bitshift;
	uint32 TileKey = (TileAddr >> GPUPack.BG.TileShift) | (col << 14) | (cache_num << 12); //TileAddr(16) >> TileShift(min 4) => max 12bits
	tile_cache_t *cache_ptr = tile_get_cache(cache_num, TileKey);

	if (!cache_ptr) {//tile not cached
		if (tile_cached[cache_num] == (TILE_CACHE_SIZE-1)) {
			tile_clean_cache(cache_num, 0);
			if (tile_cached[cache_num] == (TILE_CACHE_SIZE-1)) {debug_log("cache full!!!"); return false;}
		}
		cache_ptr = tile_insert_cache(cache_num, TileKey);

		uint8 *pCache = tile_texture[cache_num] + ((cache_ptr->text_idx >> 6) << 12) + ((cache_ptr->text_idx & 63) << 3);
		cache_ptr->tile_type = pspConvertTile<HIRES>((u8*)NO_CPU_CACHE(pCache), TileAddr, col) ? TRUE : BLANK_TILE;
	}

	u = (cache_ptr->text_idx & 63) << 3;
	v = (cache_ptr->text_idx >> 6) << 3;
	return cache_ptr->tile_type != BLANK_TILE;
}

// Adds a sprite showing the given part of the tile at u, v. Vertices are in
// uncached memory, so the 10 halfwords are written as 5 words.
static inline void pspAddSprite (uint32 Tile, uint32 u, uint32 v, s32 x0, s32 x1, s32 y, uint32 StartPixel, uint32 Width, uint32 StartLine, uint32 LineCount, short z)
{
	typedef uint32 __attribute__((may_alias)) vertex_word_t;
	struct Vertex *vertex = vertices_ptr[current_bitshift];
	uint32 u0, u1, v0, v1;

	if (vertex == vertices_end[current_bitshift]) {
		debug_log("!!ran out of vertices !!");
		return;
	}

	if (Tile & H_FLIP) {
		u0 = u + 8 - StartPixel;
		u1 = u0 - Width;
	} else {
		u0 = u + StartPixel;
		u1 = u0 + Width;
	}
	if (Tile & V_FLIP) {
		v0 = v + 8 - StartLine;
		v1 = v0 - LineCount;
	} else {
		v0 = v + StartLine;
		v1 = v0 + LineCount;
	}

	vertex_word_t *w = (vertex_word_t *) vertex;
	uint32 z16 = (uint16) z;
	w[0] = u0 | (v0 << 16);
	w[1] = (uint16) x0 | ((uint32) y << 16);
	w[2] = z16 | (u1 << 16);
	w[3] = v1 | ((uint32) x1 << 16);
	w[4] = (uint16) (y + LineCount) | (z16 << 16);

	vertices_ptr[current_bitshift] = vertex + 2;
}

void pspDrawTile16 (uint32 Tile, s32 x,s32 y, uint32 StartLine,uint32 LineCount,short realZ2) {
	uint32 u, v;
	if (pspFindTile<false>(Tile, u, v))
		pspAddSprite(Tile, u, v, x, x + 8, y, 0, 8, StartLine, LineCount, realZ2);
}

// For tiles that are not in the cache yet
static bool __attribute__((noinline)) pspFindNewTile (uint32 Tile, uint32 &u, uint32 &v)
{
	return pspFindTile<false>(Tile, u, v);
}

// Draws count whole tiles of a background row the way pspDrawTile16 does. left
// and right are the same row in the two halves of the tile map, and column is the
// first tile in them, counted in 8 pixels. Tiles of 16 pixels consist of 4, and
// half is 16 if the row is in the lower half of them.
template<bool LARGE>
static inline void pspDrawRow (const uint16 *left, const uint16 *right, uint32 column, int count, s32 x, s32 y,
	uint32 StartLine, uint32 LineCount, short Z1, short Z2, uint32 half)
{
	typedef uint32 __attribute__((may_alias)) vertex_word_t;

	const int		cache_num = current_bitshift;
	tile_cache_t	**cache = tile_cache_ptr[cache_num];
	const uint32	first = GPUPack.BG.TileAddress >> GPUPack.BG.TileShift;
	const uint32	last = 0xffff >> GPUPack.BG.TileShift;
	const uint32	mask = GPUPack.BG.DirectColourMode ? 0 : GPUPack.BG.PaletteMask;
	const uint32	shift = GPUPack.BG.PaletteShift;
	const uint32	base = ((GPUPack.BG.DirectColourMode ? 0 : GPUPack.BG.StartPalette) << 14) | (cache_num << 12);
	const s32		now = render_timestamp;
	vertex_word_t	*w = (vertex_word_t *) vertices_ptr[cache_num];
	vertex_word_t	*end = (vertex_word_t *) vertices_end[cache_num];
	uint32			previous = 0xffffffff;		// not a tile
	bool			visible = false;
	uint32			w0 = 0, w2 = 0, v1 = 0, w4 = 0;

	for (; count > 0; count--, x += 8, column++)
	{
		uint32	Tile;

		if (LARGE)
		{
			const uint32	entry = ((column & 64) ? right : left)[(column >> 1) & 31];

			// The additions may carry over to the flags
			Tile = entry + ((entry & V_FLIP) ? 16 - half : half) + ((entry & H_FLIP) ? 1 - (column & 1) : (column & 1));
			Tile |= (entry & 0x2000) << 16;
		}
		else
			Tile = ((column & 32) ? right : left)[column & 31];

		if (Tile != previous)
		{
			const uint32	key = ((first + (Tile & 0x3ff)) & last) | (base + ((((Tile >> 10) & mask) << shift) << 14));
			tile_cache_t	*p = cache[key & TILE_HASH_MASK];
			uint32			u, v;

			previous = Tile;
			while (p && p->key != key)
				p = p->next;

			if (p)
			{
				p->used = now;
				visible = p->tile_type != BLANK_TILE;
				u = (p->text_idx & 63) << 3;
				v = (p->text_idx >> 6) << 3;
			}
			else
				visible = pspFindNewTile(Tile, u, v);

			if (!visible)
				continue;

			const uint32	z = (uint16) ((Tile & (LARGE ? 0x20000000 : 0x2000)) ? Z2 : Z1);
			uint32			u1;

			if (Tile & H_FLIP)
			{
				u1 = u;
				u += 8;
			}
			else
				u1 = u + 8;

			if (Tile & V_FLIP)
			{
				v += 8 - StartLine;
				v1 = v - LineCount;
			}
			else
			{
				v += StartLine;
				v1 = v + LineCount;
			}

			w0 = u | (v << 16);
			w2 = z | (u1 << 16);
			w4 = (uint16) (y + LineCount) | (z << 16);
		}
		else
		if (!visible)
			continue;

		if (w == end)
		{
			debug_log("!!ran out of vertices !!");
			break;
		}

		w[0] = w0;
		w[1] = (uint16) x | ((uint32) y << 16);
		w[2] = w2;
		w[3] = v1 | ((uint32) (x + 8) << 16);
		w[4] = w4;
		w += 5;
	}

	vertices_ptr[cache_num] = (struct Vertex *) w;
}

void pspDrawTileRow (const uint16 *left, const uint16 *right, uint32 column, int count, s32 x, s32 y,
	uint32 StartLine, uint32 LineCount, short Z1, short Z2, uint32 half)
{
	if (GPUPack.BG.TileSize == 8)
		pspDrawRow<false>(left, right, column, count, x, y, StartLine, LineCount, Z1, Z2, half);
	else
		pspDrawRow<true>(left, right, column, count, x, y, StartLine, LineCount, Z1, Z2, half);
}

void pspDrawClippedTile16 (uint32 Tile, s32 x,s32 y,uint32 StartPixel, uint32 Width,uint32 StartLine, uint32 LineCount,short realZ2) {
	uint32 u, v;
	if (pspFindTile<false>(Tile, u, v))
		pspAddSprite(Tile, u, v, x + StartPixel, x + StartPixel + Width, y, StartPixel, Width, StartLine, LineCount, realZ2);
}

void pspDrawHiResTile16 (uint32 Tile, s32 x,s32 y, uint32 StartLine,uint32 LineCount,short realZ2) {
	uint32 u, v;
	if (pspFindTile<true>(Tile, u, v))
		pspAddSprite(Tile, u, v, x, x + 4, y, 0, 8, StartLine, LineCount, realZ2);
}

void pspDrawHiResClippedTile16 (uint32 Tile, s32 x,s32 y,uint32 StartPixel, uint32 Width,uint32 StartLine, uint32 LineCount,short realZ2) {
	uint32 u, v;
	if (pspFindTile<true>(Tile, u, v))
		pspAddSprite(Tile, u, v, x + (StartPixel >> 1), x + ((StartPixel + Width) >> 1), y, StartPixel, Width, StartLine, LineCount, realZ2);
}

void pspDrawLargePixel16 (uint32 Tile, s32 x,s32 y,uint32 StartPixel, uint32 Pixels,uint32 StartLine, uint32 LineCount,short realZ2) {
	uint32 u, v;
	if (!pspFindTile<false>(Tile, u, v)) return;

	if (_verticesCol_ptr==_verticesCol_end){
		debug_log("!!ran out of vertices !!");
		return;
	}

	u += (Tile & H_FLIP) ? 7 - StartPixel : StartPixel;
	v += (Tile & V_FLIP) ? 7 - StartLine : StartLine;

	_verticesCol_ptr[0].x = x; _verticesCol_ptr[0].y = y; _verticesCol_ptr[0].z = realZ2;
	_verticesCol_ptr[1].x = x+Pixels; _verticesCol_ptr[1].y = y+LineCount; _verticesCol_ptr[1].z = realZ2;
	_verticesCol_ptr[0].u=u;
	_verticesCol_ptr[1].u=u+1;
	_verticesCol_ptr[0].v=v;
	_verticesCol_ptr[1].v=v+1;
	_verticesCol_ptr+=2;
}
