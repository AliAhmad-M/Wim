#include "input.hpp"
#include "utf8.hpp"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#include <ctype.h>
#include <string.h>

static DWORD g_original_in_mode = 0;
static UINT g_original_out_cp = 0;
static UINT g_original_in_cp = 0;
static bool g_in_mode_saved = false;
static bool g_left_button_down = false;
static int g_pending_repeat_count = 0;
static input_event_t g_pending_repeat_evt;
static wchar_t g_high_surrogate = 0;

void init_console_input() {
    g_original_out_cp = GetConsoleOutputCP();
    g_original_in_cp = GetConsoleCP();
    SetConsoleOutputCP(CP_UTF8);
    SetConsoleCP(CP_UTF8);

    HANDLE h_in = GetStdHandle(STD_INPUT_HANDLE);
    if (GetConsoleMode(h_in, &g_original_in_mode)) {
        g_in_mode_saved = true;
        DWORD raw_mode = (g_original_in_mode | ENABLE_EXTENDED_FLAGS | ENABLE_WINDOW_INPUT | ENABLE_MOUSE_INPUT) &
                         ~(ENABLE_PROCESSED_INPUT | ENABLE_LINE_INPUT | ENABLE_ECHO_INPUT | ENABLE_QUICK_EDIT_MODE);
        SetConsoleMode(h_in, raw_mode);
    }
    g_left_button_down = false;
    g_pending_repeat_count = 0;
    g_high_surrogate = 0;
}

void cleanup_console_input() {
    if (g_in_mode_saved) {
        HANDLE h_in = GetStdHandle(STD_INPUT_HANDLE);
        SetConsoleMode(h_in, g_original_in_mode);
        g_in_mode_saved = false;
    }
    if (g_original_out_cp != 0) SetConsoleOutputCP(g_original_out_cp);
    if (g_original_in_cp != 0) SetConsoleCP(g_original_in_cp);
}

input_event_t read_input_event() {
    if (g_pending_repeat_count > 0) {
        g_pending_repeat_count--;
        return g_pending_repeat_evt;
    }

    HANDLE h_in = GetStdHandle(STD_INPUT_HANDLE);
    INPUT_RECORD rec;
    DWORD count = 0;

    while (ReadConsoleInputW(h_in, &rec, 1, &count) && count > 0) {
        if (rec.EventType == WINDOW_BUFFER_SIZE_EVENT) {
            input_event_t evt = {};
            evt.type = EVT_RESIZE;
            return evt;
        }

        if (rec.EventType == MOUSE_EVENT) {
            const MOUSE_EVENT_RECORD& mer = rec.Event.MouseEvent;
            input_event_t evt = {};
            evt.mouse_x = mer.dwMousePosition.X;
            evt.mouse_y = mer.dwMousePosition.Y;

            if (mer.dwEventFlags & MOUSE_WHEELED) {
                short delta = (short)HIWORD(mer.dwButtonState);
                evt.type = EVT_MOUSE_WHEEL;
                evt.wheel_delta = (delta > 0) ? 1 : -1;
                return evt;
            }

            bool left_now = (mer.dwButtonState & FROM_LEFT_1ST_BUTTON_PRESSED) != 0;
            if ((mer.dwEventFlags == 0 || (mer.dwEventFlags & DOUBLE_CLICK)) && left_now && !g_left_button_down) {
                g_left_button_down = true;
                evt.type = EVT_MOUSE_CLICK;
                return evt;
            }
            if ((mer.dwEventFlags & MOUSE_MOVED) && left_now && g_left_button_down) {
                evt.type = EVT_MOUSE_DRAG;
                return evt;
            }
            if (mer.dwEventFlags == 0 && !left_now && g_left_button_down) {
                g_left_button_down = false;
                evt.type = EVT_MOUSE_RELEASE;
                return evt;
            }
            continue;
        }

        if (rec.EventType == KEY_EVENT) {
            const KEY_EVENT_RECORD& ker = rec.Event.KeyEvent;
            if (!ker.bKeyDown) continue;

            WORD vk = ker.wVirtualKeyCode;
            if (vk == VK_SHIFT || vk == VK_CONTROL || vk == VK_MENU ||
                vk == VK_LWIN || vk == VK_RWIN || vk == VK_CAPITAL) {
                continue;
            }

            DWORD ks = ker.dwControlKeyState;
            bool ctrl = (ks & (LEFT_CTRL_PRESSED | RIGHT_CTRL_PRESSED)) != 0;
            bool alt = (ks & (LEFT_ALT_PRESSED | RIGHT_ALT_PRESSED)) != 0;
            bool shift = (ks & SHIFT_PRESSED) != 0;
            bool altgr = ((ks & RIGHT_ALT_PRESSED) != 0) && ctrl;

            DWORD queued = 0;
            GetNumberOfConsoleInputEvents(h_in, &queued);

            input_event_t evt = {};
            evt.type = EVT_KEY;
            evt.ctrl = altgr ? false : ctrl;
            evt.alt = altgr ? false : alt;
            evt.shift = shift;
            evt.is_paste_burst = (queued > 3);

            switch (vk) {
            case VK_UP:     evt.special = SKEY_UP; break;
            case VK_DOWN:   evt.special = SKEY_DOWN; break;
            case VK_LEFT:   evt.special = SKEY_LEFT; break;
            case VK_RIGHT:  evt.special = SKEY_RIGHT; break;
            case VK_HOME:   evt.special = SKEY_HOME; break;
            case VK_END:    evt.special = SKEY_END; break;
            case VK_PRIOR:  evt.special = SKEY_PGUP; break;
            case VK_NEXT:   evt.special = SKEY_PGDN; break;
            case VK_DELETE: evt.special = SKEY_DELETE; break;
            case VK_BACK:   evt.special = SKEY_BACKSPACE; break;
            case VK_RETURN: evt.special = SKEY_ENTER; break;
            case VK_TAB:    evt.special = SKEY_TAB; break;
            case VK_ESCAPE: evt.special = SKEY_ESCAPE; break;
            default:        evt.special = SKEY_NONE; break;
            }

            if (evt.special != SKEY_NONE) {
                if (ker.wRepeatCount > 1) {
                    g_pending_repeat_evt = evt;
                    g_pending_repeat_count = (int)ker.wRepeatCount - 1;
                }
                return evt;
            }

            wchar_t wc = ker.uChar.UnicodeChar;

            // Handle Ctrl+<letter> and Ctrl+/ (VK_OEM_2 or ASCII 0x1F)
            if (evt.ctrl) {
                if (vk >= 'A' && vk <= 'Z') {
                    evt.ch = tolower(vk);
                    return evt;
                }
                if (vk == VK_OEM_2 || vk == VK_DIVIDE || wc == 0x1F) {
                    evt.ch = '/';
                    return evt;
                }
                if (wc == 0x1E || vk == '6') {
                    evt.ch = '^';
                    return evt;
                }
            }

            // Handle UTF-16 surrogate pairs for non-BMP characters (e.g. emojis / math symbols)
            if (wc >= 0xD800 && wc <= 0xDBFF) {
                g_high_surrogate = wc;
                continue;
            }

            uint32_t cp = (uint32_t)wc;
            if (wc >= 0xDC00 && wc <= 0xDFFF) {
                if (g_high_surrogate != 0) {
                    cp = 0x10000u + (((uint32_t)g_high_surrogate - 0xD800u) << 10) + ((uint32_t)wc - 0xDC00u);
                    g_high_surrogate = 0;
                } else {
                    continue;
                }
            } else {
                g_high_surrogate = 0;
            }

            if (cp >= 32 && cp != 0x7F) {
                std::string encoded = utf8_encode_cp(cp);
                if (!encoded.empty() && encoded.size() < sizeof(evt.utf8)) {
                    memcpy(evt.utf8, encoded.data(), encoded.size());
                    evt.utf8[encoded.size()] = '\0';
                    evt.ch = (cp < 127) ? (int)cp : 0;
                    if (ker.wRepeatCount > 1) {
                        g_pending_repeat_evt = evt;
                        g_pending_repeat_count = (int)ker.wRepeatCount - 1;
                    }
                    return evt;
                }
            }
        }
    }

    input_event_t none = {};
    none.type = EVT_NONE;
    return none;
}
