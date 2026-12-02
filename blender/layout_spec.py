"""
Single source of truth for the Kutija K-77 (ST-224 emulation) hardware geometry,
control coordinates, labels, and layout metadata.

Coordinate convention:
- (u, v) in [0..100] x [0..100] matching the orthographic 1.4504:1 faceplate frame
  where u increases left->right and v increases top->bottom.
- Physical Blender world dimensions:
  FRAME_W = 0.290 m (290 mm)
  FRAME_H = 0.200 m (200 mm)
  So 1% in u = 2.90 mm, 1% in v = 2.00 mm.
"""

FRAME_W = 0.290
FRAME_H = 0.200
ASPECT = FRAME_W / FRAME_H  # 1.45

def uv_to_xy(u: float, v: float):
    """Convert normalized (u, v) in [0..100] to Blender (x, y) in meters."""
    x = (u / 100.0 - 0.5) * FRAME_W
    y = (0.5 - v / 100.0) * FRAME_H
    return x, y

def du_to_dx(du: float) -> float:
    return (du / 100.0) * FRAME_W

def dv_to_dy(dv: float) -> float:
    return (dv / 100.0) * FRAME_H

# ---------------------------------------------------------------------------
# 22 Effects around the 11-position rotary selector (centered at u=15.0, v=27.6)
# Angles in degrees: 0 = 3 o'clock, +90 = 12 o'clock, -90 = 6 o'clock
# Ordered counter-clockwise from 11 o'clock around the bottom to 1 o'clock
# ---------------------------------------------------------------------------
EFFECT_POSITIONS = [
    # (index, angle_deg, bank_a_label, bank_b_label, label_u, label_v, align)
    (0,  118, "TIME STRETCH",  "SCRATCH",        10.5, 19.3, "center"),
    (1,  147, "DELAY",         "REVERB",          8.9, 23.0, "right"),
    (2,  176, "FLANGER",       "STEP CRY",        8.7, 26.9, "right"),
    (3,  204, "CHORUS",        "PHASER",          9.4, 30.8, "right"),
    (4,  233, "PITCH SHIFTER", "DIMENSION",      10.6, 34.6, "right"),
    (5,  270, "DISTORTION",    "RING MODULATOR", 15.0, 37.0, "center"),
    (6,  307, "LOW-PASS",      "HIGH-PASS",      19.5, 34.6, "left"),
    (7,  335, "EXTREME EQ",    "RESONANCE",      20.6, 31.0, "left"),
    (8,    3, "LO-FI EFFECT",  "COMPRESSOR",     21.1, 27.3, "left"),
    (9,   32, "TREMOLO",       "AUTO PAN",       20.4, 23.3, "left"),
    (10,  62, "VOLUME/BASS",   "EXCITER",        19.2, 19.4, "center"),
]

# ---------------------------------------------------------------------------
# Rotary Knobs
# ---------------------------------------------------------------------------
KNOBS = [
    {
        "id": "effect_selector",
        "u": 15.0, "v": 27.6,
        "well_r": 0.0138,
        "cap_r": 0.0102,
        "height": 0.0125,
        "style": "selector",   # sculpted pointer ridge
        "default_angle_deg": 118.0,  # pointing to TIME STRETCH / SCRATCH
    },
    {
        "id": "edit2",
        "u": 10.6, "v": 48.0,
        "well_r": 0.0130,
        "cap_r": 0.0096,
        "height": 0.0120,
        "style": "pot",
        "default_angle_deg": 135.0,
    },
    {
        "id": "output",
        "u": 64.6, "v": 14.8,
        "well_r": 0.0118,
        "cap_r": 0.0085,
        "height": 0.0115,
        "style": "pot",
        "default_angle_deg": 60.0,
    },
    {
        "id": "input",
        "u": 87.0, "v": 14.8,
        "well_r": 0.0118,
        "cap_r": 0.0085,
        "height": 0.0115,
        "style": "pot",
        "default_angle_deg": 110.0,
    },
]

# ---------------------------------------------------------------------------
# Vertical Thumbwheel (EDIT 1)
# ---------------------------------------------------------------------------
EDIT1_WHEEL = {
    "id": "edit1",
    "u": 7.2, "v": 76.2,
    "w_u": 5.4, "h_v": 21.0,
}

# ---------------------------------------------------------------------------
# Central Dark Recessed Bay & 6-Digit LED Window
# ---------------------------------------------------------------------------
CENTER_BAY = {
    "u0": 27.8, "v0": 22.0,
    "u1": 71.2, "v1": 55.2,
    "radius_m": 0.0045,
}

LED_WINDOW = {
    "u0": 42.4, "v0": 25.8,
    "u1": 69.8, "v1": 35.6,
    "radius_m": 0.0022,
}

# ---------------------------------------------------------------------------
# Rubber Buttons (id, u, v, w_u, h_v, shape, group, cap_mark, height_m)
# shape: "pill", "small_round", "large_pill", "bank", "square"
# ---------------------------------------------------------------------------
BUTTONS = [
    # Left Effect section
    {"id": "effect_ab",    "u": 22.0, "v": 42.5, "w": 6.1, "h": 2.7, "shape": "pill",       "bay": False},
    {"id": "effect_onoff", "u": 22.0, "v": 48.1, "w": 6.1, "h": 2.7, "shape": "pill",       "bay": False},
    {"id": "pad_enable",   "u": 22.0, "v": 53.7, "w": 6.1, "h": 2.7, "shape": "pill",       "bay": False},
    {"id": "effect_sync",  "u": 15.6, "v": 60.4, "w": 4.2, "h": 4.5, "shape": "square",     "bay": False},

    # Central Bay - Song / Left column
    {"id": "song_rec",     "u": 31.0, "v": 30.2, "w": 2.6, "h": 2.8, "shape": "small",      "bay": True, "cap_mark": "red_dot"},
    {"id": "song_play",    "u": 36.2, "v": 30.2, "w": 6.0, "h": 2.8, "shape": "pill",       "bay": True},
    {"id": "playlist",     "u": 34.4, "v": 36.7, "w": 8.0, "h": 2.9, "shape": "pill",       "bay": True},
    {"id": "tap_bpm",      "u": 34.4, "v": 44.0, "w": 8.4, "h": 3.3, "shape": "pill",       "bay": True},
    {"id": "auto_sync",    "u": 34.4, "v": 51.5, "w": 8.4, "h": 3.3, "shape": "pill",       "bay": True},

    # Central Bay - Edit / Backup / Special
    {"id": "copy",         "u": 45.0, "v": 42.2, "w": 2.6, "h": 3.0, "shape": "small",      "bay": True},
    {"id": "delete",       "u": 51.2, "v": 42.2, "w": 2.6, "h": 3.0, "shape": "small",      "bay": True},
    {"id": "minus",        "u": 60.6, "v": 41.8, "w": 5.0, "h": 2.5, "shape": "pill",       "bay": True},
    {"id": "plus",         "u": 66.6, "v": 41.8, "w": 5.0, "h": 2.5, "shape": "pill",       "bay": True},
    {"id": "exit",         "u": 44.7, "v": 51.4, "w": 6.3, "h": 3.2, "shape": "pill",       "bay": True},
    {"id": "backup_load",  "u": 51.5, "v": 51.5, "w": 2.4, "h": 2.9, "shape": "small",      "bay": True},
    {"id": "backup_save",  "u": 55.0, "v": 51.5, "w": 2.4, "h": 2.9, "shape": "small",      "bay": True},
    {"id": "backup_media", "u": 59.5, "v": 51.5, "w": 4.2, "h": 2.9, "shape": "pill",       "bay": True},
    {"id": "special",      "u": 66.3, "v": 51.5, "w": 5.5, "h": 3.2, "shape": "pill",       "bay": True},

    # Right Sampling section
    {"id": "grade",        "u": 76.3, "v": 32.5, "w": 2.5, "h": 3.3, "shape": "small",      "bay": False},
    {"id": "mono_stereo",  "u": 80.6, "v": 32.5, "w": 2.5, "h": 3.3, "shape": "small",      "bay": False},
    {"id": "resample",     "u": 87.5, "v": 32.5, "w": 6.8, "h": 3.3, "shape": "pill",       "bay": False},
    {"id": "record",       "u": 79.0, "v": 41.4, "w": 7.8, "h": 4.3, "shape": "large_pill", "bay": False, "cap_mark": "orange_bar"},
    {"id": "sample_play",  "u": 88.6, "v": 41.4, "w": 7.8, "h": 4.3, "shape": "large_pill", "bay": False, "cap_mark": "play_stop"},
    {"id": "pad_assign",   "u": 77.8, "v": 49.5, "w": 6.0, "h": 2.8, "shape": "pill",       "bay": False},
    {"id": "capacity",     "u": 83.8, "v": 49.5, "w": 2.4, "h": 2.9, "shape": "small",      "bay": False},
    {"id": "erase",        "u": 87.8, "v": 49.5, "w": 2.4, "h": 2.9, "shape": "small",      "bay": False},
    {"id": "optimize",     "u": 91.8, "v": 49.5, "w": 2.4, "h": 2.9, "shape": "small",      "bay": False},

    # Right Function & Banks
    {"id": "func_pad",     "u": 90.5, "v": 57.5, "w": 6.5, "h": 3.0, "shape": "pill",       "bay": False},
    {"id": "func_song",    "u": 90.5, "v": 62.2, "w": 6.5, "h": 3.0, "shape": "pill",       "bay": False},
    {"id": "bank_1",       "u": 90.5, "v": 71.5, "w": 7.0, "h": 4.3, "shape": "bank",       "bay": False, "cap_text": "BANK  1"},
    {"id": "bank_2",       "u": 90.5, "v": 79.3, "w": 7.0, "h": 4.3, "shape": "bank",       "bay": False, "cap_text": "BANK  2"},
    {"id": "bank_3",       "u": 90.5, "v": 87.2, "w": 7.0, "h": 4.3, "shape": "bank",       "bay": False, "cap_text": "BANK  3"},
]

# ---------------------------------------------------------------------------
# Performance Pads (curved arc layout matching the hardware)
# angle_deg: positive = CCW rotation in XY plane (left tilts down)
# ---------------------------------------------------------------------------
PADS = [
    # Top row: 1, 3, 5, 7
    {"id": "pad_1",  "u": 29.0, "v": 69.5, "w": 10.6, "h": 7.0, "angle":  9.5, "num": "1",      "top": "LEVEL",        "bot": "BAR LENGTH"},
    {"id": "pad_3",  "u": 42.7, "v": 67.3, "w": 10.6, "h": 7.0, "angle":  2.5, "num": "3",      "top": "START POINT",  "bot": "TIME SIG"},
    {"id": "pad_5",  "u": 56.6, "v": 67.3, "w": 10.6, "h": 7.0, "angle": -2.5, "num": "5",      "top": "END POINT",    "bot": "PRE COUNT"},
    {"id": "pad_7",  "u": 70.3, "v": 69.5, "w": 10.6, "h": 7.0, "angle": -9.5, "num": "7",      "top": "REVERSE",      "bot": "CLICK VOLUME"},

    # Bottom row: SOURCE, 2, 4, 6, 8
    {"id": "source", "u": 23.4, "v": 81.8, "w": 10.5, "h": 6.8, "angle": 11.0, "num": "SOURCE", "top": "SOURCE MIX",   "bot": ""},
    {"id": "pad_2",  "u": 36.4, "v": 79.0, "w": 10.5, "h": 6.8, "angle":  5.0, "num": "2",      "top": "TUNING",       "bot": "QUANTIZE"},
    {"id": "pad_4",  "u": 49.6, "v": 78.2, "w": 10.5, "h": 6.8, "angle":  0.0, "num": "4",      "top": "OFFSET",       "bot": "SHIFT"},
    {"id": "pad_6",  "u": 62.8, "v": 79.0, "w": 10.5, "h": 6.8, "angle": -5.0, "num": "6",      "top": "PANNING",      "bot": "SWING"},
    {"id": "pad_8",  "u": 75.6, "v": 81.8, "w": 10.5, "h": 6.8, "angle":-11.0, "num": "8",      "top": "TRIGGER/GATE", "bot": "MIDI"},

    # Bottom center wide pill pad
    {"id": "loop_mark", "u": 49.6, "v": 89.2, "w": 25.4, "h": 6.3, "angle": 0.0, "num": "LOOP/MARK", "top": "", "bot": ""},
]

# ---------------------------------------------------------------------------
# LED Indicators (id, u, v, r_m, color, lit_in_preview)
# ---------------------------------------------------------------------------
LEDS = [
    {"id": "led_effect_a",    "u": 17.6, "v": 41.4, "r": 0.0014, "color": "green",  "lit": True},
    {"id": "led_effect_b",    "u": 17.6, "v": 43.9, "r": 0.0014, "color": "amber",  "lit": False},
    {"id": "led_effect_on",   "u": 17.6, "v": 48.1, "r": 0.0012, "color": "red",    "lit": False},
    {"id": "led_pad_enable",  "u": 17.6, "v": 53.7, "r": 0.0012, "color": "red",    "lit": False},
    {"id": "led_song_rec",    "u": 29.8, "v": 26.2, "r": 0.0011, "color": "red",    "lit": False},
    {"id": "led_song_play",   "u": 33.2, "v": 26.2, "r": 0.0011, "color": "green",  "lit": False},
    {"id": "led_playlist",    "u": 29.5, "v": 36.7, "r": 0.0011, "color": "red",    "lit": False},
    {"id": "led_auto_sync",   "u": 29.5, "v": 51.5, "r": 0.0011, "color": "red",    "lit": False},
    {"id": "led_peak",        "u": 85.4, "v": 21.8, "r": 0.0012, "color": "red",    "lit": False},
    {"id": "led_bank_1",      "u": 85.4, "v": 71.5, "r": 0.0017, "color": "red",    "lit": True},
    {"id": "led_bank_2",      "u": 85.4, "v": 79.3, "r": 0.0017, "color": "red",    "lit": False},
    {"id": "led_bank_3",      "u": 85.4, "v": 87.2, "r": 0.0017, "color": "red",    "lit": False},
]
