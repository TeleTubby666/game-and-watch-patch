/**
 * Mario's game-select custom entries (overview in game_select.c).
 *
 * Custom entries use ids that are not gnw_mode values. Stock code copies the
 * selected id into gnw_mode only after an A-press on an entry that differs
 * from the current mode, so custom ids are handled here before the stock
 * input handler ever sees them.
 */
#include "main.h"
#include "stock_firmware.h"
#include "game_select.h"
#include "smb3.h"

#if GAME_SELECT_MENU

#define FB_WIDTH GAME_SELECT_FB_WIDTH

// Stock game-select panel geometry.
#define PANEL_X 87
#define PANEL_Y 31
#define PANEL_W 146
#define PANEL_H 194
#define ICON_X 112
#define ICON_Y 40
#define ICON_PITCH 64
#define ICON_W 96
#define ICON_H 48
#define VISIBLE_ENTRIES 3

#define UI_PALETTE 0xF0
#define CURSOR_TILE 0x3B
#define DIRTY_RECT_GAME_SELECT 3

#define GAME_SELECT_ID_SMB1 0x10
#define GAME_SELECT_ID_SMB2 0x20
#define GAME_SELECT_ID_BALL 0x08
// Custom entry i's id. Not gnw_mode bits; must never reach gnw_mode.
#define GAME_SELECT_ID_CUSTOM(i) (0x0100 << (i))

#define ICON_SIZE (ICON_W * ICON_H / 2)

#if SMB3
GAME_SELECT_ICON_POINTER(MARIO_GAME_SELECT_SMB3_ICON);
static uint8_t smb3_icon[ICON_SIZE];
// Its place in custom[]; it's handled in mario_game_select_handle_input.
#define CUSTOM_SMB3 0
#endif
#if GNW_AMALGAM
GAME_SELECT_ICON_POINTER(MARIO_GAME_SELECT_SWITCH_ICON);
static uint8_t switch_icon[ICON_SIZE];
#endif
#if GAME_SELECT_DUAL_BOOT
GAME_SELECT_ICON_POINTER(MARIO_GAME_SELECT_DUAL_BOOT_ICON);
static uint8_t dual_boot_icon[ICON_SIZE];
#endif

static const game_select_custom_t custom[] = {
#if SMB3
    { &MARIO_GAME_SELECT_SMB3_ICON, smb3_icon, NULL },
#endif
#if GNW_AMALGAM
    { &MARIO_GAME_SELECT_SWITCH_ICON, switch_icon, game_select_switch },
#endif
#if GAME_SELECT_DUAL_BOOT
    { &MARIO_GAME_SELECT_DUAL_BOOT_ICON, dual_boot_icon, launch_dual_boot },
#endif
};

#define N_CUSTOM (sizeof(custom) / sizeof(custom[0]))

static const struct {
    uint16_t id;
    uint8_t tile;          // Stock iconset tile index.
} stock_entries[] = {
    { GAME_SELECT_ID_SMB1, 0x41 },
    { GAME_SELECT_ID_SMB2, 0x47 },
    { GAME_SELECT_ID_BALL, 0x71 },
};

#define N_STOCK_ENTRIES (sizeof(stock_entries) / sizeof(stock_entries[0]))

static uint8_t n_visible_entries(){
    return N_STOCK_ENTRIES + game_select_n_custom(N_CUSTOM);
}

/**
 * The entry (stock entries, then custom[]) at menu position `pos`: SMB3
 * follows SMB2 instead of BALL.
 */
static uint8_t entry_at(uint8_t pos){
#if SMB3
    if(pos == 2) return N_STOCK_ENTRIES + CUSTOM_SMB3;
    if(pos == 3) return 2;
#endif
    return pos;
}

static uint16_t entry_id(uint8_t i){
    return i < N_STOCK_ENTRIES ? stock_entries[i].id : GAME_SELECT_ID_CUSTOM(i - N_STOCK_ENTRIES);
}

/**
 * Returns the menu position of `id`; unknown ids (e.g. the menu was opened
 * from the clock) map to the first entry, matching stock behavior.
 */
static uint8_t entry_pos(uint16_t id){
    for(uint8_t pos = 0; pos < n_visible_entries(); pos++){
        if(entry_id(entry_at(pos)) == id) return pos;
    }
    return 0;
}

uint16_t mario_game_select_next(uint16_t choice){
    uint8_t n = n_visible_entries();
    return entry_id(entry_at((entry_pos(choice) + 1) % n));
}

uint16_t mario_game_select_prev(uint16_t choice){
    uint8_t n = n_visible_entries();
    return entry_id(entry_at((entry_pos(choice) + n - 1) % n));
}

#if SMB3
/**
 * Replaces main_loop_tick's ui_open_overlay(1) (GAME): stock puts the cursor
 * on the running mode, which is SMB2's while SMB3 runs.
 */
void smb3_ui_open_overlay(uint32_t is_game_select){
    stock_mario_ui_open_overlay(is_game_select);
    if(smb3_is_loaded() && *ui_game_select_choice == GAME_SELECT_ID_SMB2){
        *ui_game_select_choice = GAME_SELECT_ID_CUSTOM(CUSTOM_SMB3);
    }
}
#endif

void mario_game_select_handle_input(gamepad_t held, gamepad_t pressed){
    uint8_t i = entry_at(entry_pos(*ui_game_select_choice));
    bool force_switch = false;
    if(pressed == GAMEPAD_A && held == pressed){
#if SMB3
        if(i == N_STOCK_ENTRIES + CUSTOM_SMB3){
            // SMB3 runs as SMB2's mode.
            force_switch = smb3_pick(true, *ui_mode_on_open);
            *ui_game_select_choice = GAME_SELECT_ID_SMB2;
        }
        else if(entry_id(i) == GAME_SELECT_ID_SMB2){
            force_switch = smb3_pick(false, *ui_mode_on_open);
        }
        else
#endif
        if(i >= N_STOCK_ENTRIES){
            custom[i - N_STOCK_ENTRIES].launch();
            // Target invalid; fall back to the current mode so the stock A
            // handler just closes the menu instead of switching to a bogus mode.
            *ui_game_select_choice = *ui_mode_on_open;
        }
    }
    stock_mario_game_select_handle_input(held, pressed);
#if SMB3
    if(force_switch) *ui_req_switch_game = 1;
#endif
}

void mario_game_select_draw(uint8_t *fb, ui_rect_t *rects, uint8_t color){
    static uint8_t top = 0;
    static bool icons_ready;

    game_select_inflate_icons(custom, N_CUSTOM, ICON_SIZE, &icons_ready);
    uint8_t n = n_visible_entries();
    uint8_t selected = entry_pos(*ui_game_select_choice);
    game_select_scroll(&top, selected, n, VISIBLE_ENTRIES);

    stock_mario_ui_set_dirty_rect(&rects[DIRTY_RECT_GAME_SELECT], PANEL_X, PANEL_Y, PANEL_W, PANEL_H);
    stock_mario_ui_draw_panel(fb + PANEL_Y * FB_WIDTH + PANEL_X, PANEL_W, PANEL_H, color);

    for(uint8_t slot = 0; slot < VISIBLE_ENTRIES && top + slot < n; slot++){
        uint8_t pos = top + slot;
        uint8_t i = entry_at(pos);
        uint8_t *dst = fb + (ICON_Y + slot * ICON_PITCH) * FB_WIDTH + ICON_X;
        if(i >= N_STOCK_ENTRIES){
            game_select_blit_icon(dst, custom[i - N_STOCK_ENTRIES].pixels, ICON_W, ICON_H, UI_PALETTE);
        }
        else{
            stock_mario_ui_blit_4bpp(dst, stock_mario_ui_tile_ptr(stock_entries[i].tile), ICON_W, ICON_H, UI_PALETTE >> 4);
        }
        if(pos == selected && !((*ui_blink_counter >> 5) & 1)){
            // Stock cursor position: left of the icon, vertically centered.
            stock_mario_ui_draw_tile16(dst + 16 * FB_WIDTH - 16, stock_mario_ui_tile_ptr(CURSOR_TILE));
        }
    }

    // Scroll hints in the gaps above/below the icons, in the panel border color.
    game_select_scroll_hints(fb, PANEL_X + PANEL_W / 2, ICON_Y, ICON_PITCH, ICON_H, top, n, VISIBLE_ENTRIES, color | 1);
}

#endif
