/*
 * The block editors built into the firmware (sdk/wvui.h); ui/block_ui.c says which block each one is for.
 */
#pragma once

#include "sdk/wvui.h"

extern const struct wvui_editor mic_editor;     /* a Cab / User IR block's virtual mics (mic_editor.c) */
