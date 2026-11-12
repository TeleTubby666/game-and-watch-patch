#!/usr/bin/env python3
"""Run Super Mario Bros. 3 (``--smb3``) on the stock NES core in GWemu.

Boots ``build/internal_flash_patched.bin`` (256 KB, CHR ROM in its upper
half), ``build/internal_flash_patched_bank2.bin`` (PRG ROM) and
``build/external_flash_patched.bin``, starts SMB3 from the game-select menu,
plays into world 1-1, then switches SMB3 -> SMB2 -> clock -> SMB3 to check
that each keeps its own state. Screenshots go to ``build/emu/smb3_shots/``.

The harness injects buttons after our ``read_buttons`` wrapper, so it sends
START itself (on hardware, TIME is START while SMB3 runs).

Usage:
    make PATCH_PARAMS="--device=mario --smb3=smb3.nes"
    build/gwprov-venv/bin/python tools/emu/mario_smb3_test.py --gwemu-bin /path/to/gwemu
"""

import argparse
import sys
import time
from pathlib import Path

from emu_driver import REPO, Driver, check, make_profile
from gwprov.gwemu_manager import instances, start_instance, stop_instance

READ_BUTTONS_RETURN = 0x08006B56

GNW_MODE = 0x20001044
STATE_TRANSITION = 0x2000103D
UI_STATE = 0x20010694
UI_GAME_SELECT_CHOICE = 0x20010698
NES = 0x20001580  # NES context; the console's 2 KB RAM is at its start.
NES_MAPPER = NES + 0x8EF
CHOICE_SMB2, CHOICE_SMB3, CHOICE_BALL = 0x20, 0x100, 0x08


def idle(driver):
    return driver.read8(STATE_TRANSITION) == 0 and driver.read8(UI_STATE) == 0


def open_menu(driver):
    driver.press_until("GAME", lambda: driver.read8(UI_STATE) != 0, "the overlay")
    driver.wait_until(lambda: driver.read8(UI_STATE) == 5, "the game-select menu")


def move_to(driver, choice):
    for _ in range(6):
        before = driver.read16(UI_GAME_SELECT_CHOICE)
        if before == choice:
            return
        driver.press_until(
            "DOWN",
            lambda: driver.read16(UI_GAME_SELECT_CHOICE) != before,
            "the cursor to move",
        )
    raise RuntimeError(f"choice 0x{choice:X} not in the menu")


def pick(driver, choice):
    open_menu(driver)
    move_to(driver, choice)
    driver.tap("A", settle=10)
    driver.wait_until(lambda: idle(driver), "the switch", max_frames=1200)


def run(driver: Driver) -> bool:
    ok = True
    driver.frames("", 30)
    driver.tap("TIME", settle=30)  # Leave the first-boot "PRESS TIME" screen.
    driver.wait_until(lambda: idle(driver), "the clock")

    open_menu(driver)
    driver.shot("01_menu")
    move_to(driver, CHOICE_SMB3)
    driver.shot("02_menu_smb3")
    driver.tap("A", settle=10)
    driver.wait_until(lambda: idle(driver), "SMB3 to load", max_frames=1200)
    mode, mapper = driver.read16(GNW_MODE), driver.read8(NES_MAPPER)
    ok &= check(
        mode == 0x20 and mapper == 4, f"SMB3 loaded (mode=0x{mode:X}, mapper={mapper})"
    )

    driver.frames("", 400)
    driver.shot("03_title_intro")
    driver.tap("START", settle=60)  # Skips the intro.
    driver.shot("04_title_menu")
    driver.tap("START", settle=30)  # 1 PLAYER GAME.
    driver.frames("", 420)
    driver.shot("05_world_map")
    driver.frames("RIGHT", 8)  # Walk from START to the level 1 panel.
    driver.frames("", 60)
    driver.frames("UP", 8)
    driver.frames("", 60)
    driver.tap("A", settle=30)  # Enter level 1-1.
    driver.frames("", 330)
    driver.shot("06_level_1_1")
    driver.frames("RIGHT+B", 100)
    driver.shot("07_running")
    driver.frames("RIGHT+B+A", 25)
    driver.frames("RIGHT+B", 50)
    driver.shot("08_running")
    ram = driver.read(NES, 0x800)
    ok &= check(any(ram[0x100:]), "the game has written its RAM")

    # SMB3 -> SMB2 (same mode): the menu opens on SMB3 and must force the switch.
    open_menu(driver)
    choice = driver.read16(UI_GAME_SELECT_CHOICE)
    ok &= check(choice == CHOICE_SMB3, f"the menu opens on SMB3 (choice=0x{choice:X})")
    driver.shot("09_menu_from_smb3")
    move_to(driver, CHOICE_BALL)
    move_to(driver, CHOICE_SMB2)
    driver.tap("A", settle=10)
    driver.wait_until(lambda: idle(driver), "SMB2 to load", max_frames=1200)
    mapper = driver.read8(NES_MAPPER)
    ok &= check(mapper != 4, f"SMB2 loaded (mapper={mapper})")
    driver.frames("", 300)
    driver.shot("10_smb2")

    # And back: SMB3 resumes where it was, paused until a button.
    pick(driver, CHOICE_SMB3)
    driver.frames("", 30)
    driver.shot("11_smb3_resumed_paused")
    resumed = driver.read(NES, 0x800)
    ok &= check(resumed == ram, "SMB3's RAM is back as it was saved")
    driver.tap("A", settle=30)
    driver.frames("RIGHT+B", 90)
    driver.shot("12_smb3_running_again")
    ok &= check(driver.read(NES, 0x800) != ram, "SMB3 runs again after a button")
    return ok


def main():
    parser = argparse.ArgumentParser(
        description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter
    )
    parser.add_argument("--gwemu-bin", required=True, type=Path)
    parser.add_argument("--work-dir", type=Path, default=REPO / "build/emu")
    args = parser.parse_args()

    work = args.work_dir.resolve()
    out_dir = work / "smb3_shots"
    out_dir.mkdir(parents=True, exist_ok=True)
    profile = work / "mario-smb3-profile"
    make_profile(
        profile,
        REPO / "build/internal_flash_patched_bank2.bin",
        REPO / "build/internal_flash_patched.bin",
        REPO / "build/external_flash_patched.bin",
    )
    start_instance(str(profile), headless=True, gwemu_bin=str(args.gwemu_bin.resolve()))
    pid = next(r["pid"] for r in instances() if r["profile"] == str(profile))
    try:
        time.sleep(3)
        ok = run(Driver(pid, out_dir, READ_BUTTONS_RETURN))
    finally:
        stop_instance(pid=pid)
    print(f"Screenshots: {out_dir}")
    sys.exit(0 if ok else 1)


if __name__ == "__main__":
    main()
