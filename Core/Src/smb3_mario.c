/**
 * Super Mario Bros. 3 on the stock NES core (--smb3).
 *
 * The stock core is a full NES emulator: its mapper table has MMC3 (mapper
 * 4), which no stock game uses. SMB3 runs as g_gnw_mode 0x20 (SMB2's mode),
 * so the main loop treats it like SMB2; these hooks switch what that mode
 * loads and saves:
 *
 *   - smb3_load_hook: main_loop_tick's SMB2 load. Starts SMB3 with nes_init
 *     (or restores its state) instead when SMB3 is the selected game.
 *   - smb3_state_save: SMB2's state save when the mode is left. SMB3 keeps
 *     its own state, so SMB2's survives.
 *   - smb3_set_input: the stock pad byte never has START.
 *   - the game-select entry (game_select_mario.c).
 *
 * The ROM is read in place from internal flash: the PRG ROM fills bank 2 and
 * the CHR ROM the upper half of bank 1 (patches/mario.py).
 */
#include "main.h"
#include "stock_firmware.h"
#include "smb3.h"
#include <string.h>

#if SMB3

#define SMB3_PRG ((const uint8_t *)0x08100000)
#define SMB3_PRG_SIZE 0x40000
#define SMB3_CHR_SIZE 0x20000
#define NES_MAPPER_MMC3 4
#define NES_FLAG_PRG_RAM 4

// NES context: where nes_init keeps the CHR ROM pointer.
#define NES_CHR_PTR 0xc4c
// The cartridge's PRG RAM ($6000-$7FFF) in the core's work RAM.
#define NES_RAM_PRG_RAM 0x12d40
#define PRG_RAM_SIZE 0x2000
// The parts of the NES context and of the work RAM a state needs. Stock's
// own states (nes_state_save_core) leave out nes+0x2940..0x5070 and the
// sprite tables at ram+0x400, which the first frame after a resume (drawn
// while the game still waits for a button) is rendered from: SMB2 run in
// between left SMB3's sprites garbled there.
#define NES_STATE_A_SIZE 0x7270  // up to the CHR RAM, which a cartridge with CHR ROM doesn't use
#define NES_STATE_B 0x9270
#define NES_STATE_B_SIZE 0xaa8
#define NES_RAM_SPRITES 0x400
#define NES_RAM_SPRITES_SIZE 0x840

#define GNW_MODE_ID_SMB2 0x20

// NES context: the mapper number, and the 64 sprites nes_render_frame draws
// (u32 each: Y, tile, attributes, X).
#define NES_MAPPER 0x8ef
#define NES_SPRITES 0x2040
#define NES_SPRITE_COUNT 64
// Flags nes_ppu_render_b keeps in the attribute byte's unused bits.
#define SPRITE_TILE_BIT0 (1 << 8)
#define SPRITE_TABLE (1 << 18)          // pattern table
#define SPRITE_TILES_MASK (3 << 19)     // 1: 8x8, 2: 8x16
#define SPRITE_TILES_8X16 (2 << 19)

// Our pointer to the CHR ROM, which the patcher fills in.
__attribute__((section(".rodata.SMB3_CHR"))) const uint8_t * const volatile SMB3_CHR = NULL;

// What the game-select menu picked for mode 0x20, and what that mode holds
// now (it changes at the next load).
static bool smb3_selected;
static bool smb3_loaded;

static struct {
    bool valid;
    uint8_t nes_a[NES_STATE_A_SIZE];
    uint8_t nes_b[NES_STATE_B_SIZE];
    uint8_t sprites[NES_RAM_SPRITES_SIZE];
    uint8_t prg_ram[PRG_RAM_SIZE];
} smb3_state;

static bool mode_is_smb2(void){
    return *(volatile uint16_t *)gnw_mode_addr == GNW_MODE_ID_SMB2;
}

bool smb3_is_loaded(void){
    return smb3_loaded;
}

bool smb3_is_running(void){
    return smb3_loaded && mode_is_smb2();
}

bool smb3_pick(bool smb3, uint16_t mode_on_open){
    smb3_selected = smb3;
    // The stock menu only switches to a different mode.
    return mode_on_open == GNW_MODE_ID_SMB2 && smb3_loaded != smb3;
}

/**
 * Returns true if it loaded SMB3, false to let stock load SMB2.
 */
bool smb3_load(uint8_t *nes){
    smb3_loaded = smb3_selected;
    if(!smb3_loaded) return false;

    uint8_t *ram = *g_nes_ram;
    if(smb3_state.valid){
        memcpy(nes, smb3_state.nes_a, NES_STATE_A_SIZE);
        memcpy(nes + NES_STATE_B, smb3_state.nes_b, NES_STATE_B_SIZE);
        memcpy(ram + NES_RAM_SPRITES, smb3_state.sprites, NES_RAM_SPRITES_SIZE);
        memcpy(ram + NES_RAM_PRG_RAM, smb3_state.prg_ram, PRG_RAM_SIZE);
    }
    else{
        stock_mario_nes_init(nes, ram, 0, SMB3_PRG, SMB3_PRG_SIZE, SMB3_CHR_SIZE,
                             NES_MAPPER_MMC3, NES_FLAG_PRG_RAM);
        // nes_init expects the CHR ROM right after the PRG ROM.
        *(const uint8_t **)(nes + NES_CHR_PTR) = SMB3_CHR;
    }
    // Like stock: a resumed game waits for a button.
    stock_mario_ui_set_transition_pending(smb3_state.valid);
    return true;
}

/**
 * Replaces main_loop_tick's "ldrb r0, [r2, r1]; cbnz r0, <restore>" (is
 * SMB2's state valid?) in the SMB2 load; r8 is the NES context.
 */
void __attribute__((naked)) smb3_load_hook(void){
    __asm("                                     \n\
          push {r1, r2, r3, lr}                 \n\
          mov r0, r8                            \n\
          bl smb3_load                          \n\
          pop {r1, r2, r3, lr}                  \n\
          cbnz r0, 1f                           \n\
          ldrb r0, [r2, r1]                     \n\
          cbnz r0, 2f                           \n\
          bx lr                                 \n\
       1: b.w stock_mario_main_loop_game_loaded \n\
       2: b.w stock_mario_main_loop_smb2_restore\n\
    ");
}

void smb3_state_save(uint8_t *statebuf, uint8_t *nes, uint8_t *ram){
    if(!smb3_loaded){
        stock_mario_smb2_state_save(statebuf, nes, ram);
        return;
    }
    memcpy(smb3_state.nes_a, nes, NES_STATE_A_SIZE);
    memcpy(smb3_state.nes_b, nes + NES_STATE_B, NES_STATE_B_SIZE);
    memcpy(smb3_state.sprites, ram + NES_RAM_SPRITES, NES_RAM_SPRITES_SIZE);
    memcpy(smb3_state.prg_ram, ram + NES_RAM_PRG_RAM, PRG_RAM_SIZE);
    smb3_state.valid = true;
}

/**
 * Replaces main_loop_tick's nes_render_frame(nes). The stock sprite pass
 * takes an 8x16 sprite's pattern table from tile bit 0 and clears that bit,
 * so drawing the same sprites again (every frame while the game is frozen:
 * an overlay is open, or it waits for a button after a resume) takes odd
 * tiles from the wrong table. Stock's games only have 8x8 sprites; SMB3's
 * are 8x16. Put the bit back.
 */
void smb3_render_frame(uint8_t *nes){
    stock_mario_nes_render_frame(nes);
    if(nes[NES_MAPPER] != NES_MAPPER_MMC3) return;
    uint32_t *sprites = (uint32_t *)(nes + NES_SPRITES);
    for(uint32_t i = 0; i < NES_SPRITE_COUNT; i++){
        uint32_t sprite = sprites[i];
        if((sprite & SPRITE_TILES_MASK) == SPRITE_TILES_8X16 && (sprite & SPRITE_TABLE)){
            sprites[i] = sprite | SPRITE_TILE_BIT0;
        }
    }
}

/**
 * The unit has no START button: while SMB3 runs, TIME is START. The clock is
 * still reached with GAME, then TIME.
 */
gamepad_t smb3_buttons(gamepad_t gamepad){
    if((gamepad & GAMEPAD_TIME) && smb3_is_running() && *ui_state == 0 && *g_state_transition == 0){
        gamepad = (gamepad & ~GAMEPAD_TIME) | GAMEPAD_START;
    }
    return gamepad;
}

void smb3_set_input(uint8_t *nes, uint32_t held, uint32_t pressed){
    stock_mario_nes_set_input(nes, held, pressed);
    if(smb3_is_running() && (held & GAMEPAD_START)){
        // The pad byte is in the top byte, in the same bit order.
        *(uint32_t *)(nes + 0x880) |= GAMEPAD_START << 24;
        *(uint32_t *)(nes + 0x888) |= GAMEPAD_START << 24;
    }
}

#endif
