#include "pause.h"

#include <gba_sprites.h>
#include <gba_video.h>
#include <gba_systemcalls.h>
#include <maxmod.h>

#include "pico8.h"
#include "main.h"
#include "sprites.h"

void reset_game();

// The menu is drawn as sixteen 16x8 sprites (4 columns x 4 rows). Their
// tiles go into 2-tile slots of the sprite sheet that no sprite of the game
// references (checked against every sprite id and shape in the drawing code;
// note that cloud sprites cover the cloud sheet and Clouds0(Sprite_CloudSmall23)
// reaches into row 8, columns 24-31). While paused, the menu takes OAM entries
// 0-15, which are saved on opening and restored on closing; nothing else
// writes OAM while paused.
#define PIECES 16
static const u16 slot_tile[PIECES] = {
	SPRITE_COORDINATES(0, 8),  SPRITE_COORDINATES(2, 8),
	SPRITE_COORDINATES(4, 8),  SPRITE_COORDINATES(6, 8),
	SPRITE_COORDINATES(0, 9),  SPRITE_COORDINATES(2, 9),
	SPRITE_COORDINATES(4, 9),  SPRITE_COORDINATES(6, 9),
	SPRITE_COORDINATES(17, 8), SPRITE_COORDINATES(19, 8),
	SPRITE_COORDINATES(21, 8), SPRITE_COORDINATES(17, 9),
	SPRITE_COORDINATES(19, 9), SPRITE_COORDINATES(21, 9),
	SPRITE_COORDINATES(19, 7), SPRITE_COORDINATES(21, 7)
};
#define MENU_X (CAMERA_OFFSET_X + 32)
#define MENU_Y (CAMERA_OFFSET_Y + 48)
// sprite palette 4 is fixed: PICO-8 colors, but 13 is opaque black
#define MENU_PAL 4
#define COL_BLACK 13

// PICO-8 3x5 font, chars 32..127; bit (y*3+x) set = pixel on
static const u16 font3x5[96] = {
	0x0000, 0x2092, 0x002d, 0x5f7d, 0x2f9f, 0x52a5, 0x7adb, 0x000a,
	0x224a, 0x2922, 0x55d5, 0x05d0, 0x1400, 0x01c0, 0x2000, 0x1494,
	0x7b6f, 0x7493, 0x73e7, 0x79a7, 0x49ed, 0x79cf, 0x7bc9, 0x4927,
	0x7bef, 0x49ef, 0x0410, 0x1410, 0x4454, 0x0e38, 0x1511, 0x21a7,
	0x636a, 0x5f78, 0x7ad8, 0x7278, 0x3b58, 0x72f8, 0x12f8, 0x7a78,
	0x5f68, 0x74b8, 0x34b8, 0x5ae8, 0x7248, 0x5bf8, 0x5b58, 0x3b70,
	0x1f78, 0x6750, 0x5778, 0x3870, 0x24b8, 0x6b68, 0x2f68, 0x7f68,
	0x5aa8, 0x79e8, 0x7338, 0x324b, 0x4491, 0x6926, 0x002a, 0x7000,
	0x0022, 0x5bef, 0x7aef, 0x624e, 0x7b6b, 0x72cf, 0x12cf, 0x7a4e,
	0x5bed, 0x7497, 0x3497, 0x5aed, 0x7249, 0x5b7f, 0x5b6b, 0x3b6e,
	0x13ef, 0x676a, 0x5aef, 0x39ce, 0x2497, 0x6b6d, 0x2f6d, 0x7f6d,
	0x5aad, 0x79ed, 0x72a7, 0x64d6, 0x2492, 0x3593, 0x03e0, 0x7b50
};

static u8 menu_px[32][64];                // 4-bit color per pixel, 0 transparent
static u32 menu_tiles[PIECES][2 * 8];     // per sprite: 2 tiles, 4bpp
static OBJATTR saved_oam[PIECES];
static int menu_sel = 0;

static void rect(int x0, int y0, int x1, int y1, int c){
	for(int y = y0; y <= y1; y++)
		for(int x = x0; x <= x1; x++)
			menu_px[y][x] = c;
}

static void text(const char *s, int x, int y, int c){
	for(; *s; s++, x += 4){
		u16 g = font3x5[(*s - 32) & 0x7f];
		for(int py = 0; py < 5; py++)
			for(int px = 0; px < 3; px++)
				if(g & (1 << (py * 3 + px)))
					menu_px[y + py][x + px] = c;
	}
}

// same layout as the OldSite-GBA menu: box 32..95 x 48..78 on the PICO-8 screen
static void menu_render(){
	rect(0, 0, 63, 31, 0);
	rect(0, 0, 63, 30, COL_BLACK);
	rect(1, 1, 62, 1, 7);
	rect(1, 29, 62, 29, 7);
	rect(1, 1, 1, 29, 7);
	rect(62, 1, 62, 29, 7);
	text("paused", 20, 5, 6);
	text("continue", 14, 14, 7);
	text("reset cart", 14, 21, 7);
	text(">", 8, menu_sel ? 21 : 14, 7);

	for(int sp = 0; sp < PIECES; sp++)            // sprite sp: row sp/4, column sp%4
		for(int t = 0; t < 2; t++)
			for(int y = 0; y < 8; y++){
				u32 w = 0;
				for(int x = 0; x < 8; x++)
					w |= (u32)menu_px[(sp / 4) * 8 + y][(sp % 4) * 16 + t * 8 + x] << (x * 4);
				menu_tiles[sp][t * 8 + y] = w;
			}
}

void pause_present(){
	OBJATTR *o = (OBJATTR*)OAM;
	for(int sp = 0; sp < PIECES; sp++){
		CpuSet(menu_tiles[sp], (u8*)CHAR_BASE_BLOCK(4) + slot_tile[sp] * 32, COPY32 | (2 * 8));
		o[sp].attr0 = ATTR0_WIDE | ATTR0_COLOR_16 | (MENU_Y + (sp / 4) * 8);
		o[sp].attr1 = ATTR1_SIZE_8 | (MENU_X + (sp % 4) * 16); // wide 8 = 16x8
		o[sp].attr2 = OBJ_PALETTE(MENU_PAL) | OBJ_PRIORITY(0) | slot_tile[sp];
	}
}

static void pause_start(){
	paused = true;
	menu_sel = 0;
	for(int sp = 0; sp < PIECES; sp++)
		saved_oam[sp] = ((OBJATTR*)OAM)[sp];
	mmPause();
	mmEffectCancelAll(); // maxmod cannot pause sound effects
	menu_render();
}

static void pause_end(){
	VBlankIntrWait(); // restore during vblank, so no frame shows half of it
	for(int sp = 0; sp < PIECES; sp++)
		((OBJATTR*)OAM)[sp] = saved_oam[sp];
	paused = false;
	mmResume();
}

bool pause_update(){
	if(!paused){
		// the title screen uses START to begin the game
		if(level_index != 0 && btnp(KEY_START | KEY_SELECT)){
			pause_start();
			return true;
		}
		return false;
	}
	if(btnp(KEY_START | KEY_SELECT)){
		pause_end();
		return true; // resume next frame, so the press is not seen by the game
	}
	if(btnp(KEY_UP | KEY_DOWN))
		menu_sel = !menu_sel;
	if(btnp(KEY_BTN4 | KEY_BTN5)){
		pause_end();
		if(menu_sel == 1){
			reset_game();
			update_keys();
		}
		return true;
	}
	menu_render();
	return true;
}
