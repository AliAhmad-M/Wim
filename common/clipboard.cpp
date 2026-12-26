#include "clipboard.hpp"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>

static clipboard_data_t g_internal_clip = { "", false };
static std::string g_last_synced_os_text = "";

// Convert LF ("\n") to CRLF ("\r\n") for Windows clipboard compatibility
static std::string lf_to_crlf(const std::string& src) {
    std::string out;
    out.reserve(src.size() + 16);
    for (size_t i = 0; i < src.size(); i++) {
        if (src[i] == '\n' && (i == 0 || src[i - 1] != '\r')) {
            out += "\r\n";
        } else {
            out += src[i];
        }
    }
    return out;
}

// Convert CRLF ("\r\n") or CR ("\r") to LF ("\n")
static std::string normalize_to_lf(const std::string& src) {
    std::string out;
    out.reserve(src.size());
    for (size_t i = 0; i < src.size(); i++) {
        if (src[i] == '\r') {
            if (i + 1 < src.size() && src[i + 1] == '\n') {
                continue;
            }
            out += '\n';
        } else {
            out += src[i];
        }
    }
    return out;
}

bool clipboard_set(const std::string& text, bool is_linewise, bool sync_os) {
    g_internal_clip.text = text;
    g_internal_clip.is_linewise = is_linewise;

    if (!sync_os) {
        return true;
    }

    std::string os_payload = is_linewise ? (text + "\n") : text;
    std::string crlf_text = lf_to_crlf(os_payload);

    int wlen = MultiByteToWideChar(CP_UTF8, 0, crlf_text.c_str(), -1, NULL, 0);
    if (wlen <= 0) {
        return false;
    }

    if (!OpenClipboard(NULL)) {
        return false;
    }

    EmptyClipboard();
    HGLOBAL h_mem = GlobalAlloc(GMEM_MOVEABLE, (SIZE_T)wlen * sizeof(wchar_t));
    if (!h_mem) {
        CloseClipboard();
        return false;
    }

    wchar_t* locked = (wchar_t*)GlobalLock(h_mem);
    if (!locked) {
        GlobalFree(h_mem);
        CloseClipboard();
        return false;
    }

    MultiByteToWideChar(CP_UTF8, 0, crlf_text.c_str(), -1, locked, wlen);
    GlobalUnlock(h_mem);

    if (!SetClipboardData(CF_UNICODETEXT, h_mem)) {
        GlobalFree(h_mem);
        CloseClipboard();
        return false;
    }

    CloseClipboard();
    g_last_synced_os_text = normalize_to_lf(os_payload);
    return true;
}

clipboard_data_t clipboard_get(bool sync_os) {
    if (!sync_os) {
        return g_internal_clip;
    }

    if (!IsClipboardFormatAvailable(CF_UNICODETEXT) || !OpenClipboard(NULL)) {
        return g_internal_clip;
    }

    HANDLE h_data = GetClipboardData(CF_UNICODETEXT);
    if (!h_data) {
        CloseClipboard();
        return g_internal_clip;
    }

    const wchar_t* wtext = (const wchar_t*)GlobalLock(h_data);
    if (!wtext) {
        CloseClipboard();
        return g_internal_clip;
    }

    int u8_len = WideCharToMultiByte(CP_UTF8, 0, wtext, -1, NULL, 0, NULL, NULL);
    std::string raw_utf8;
    if (u8_len > 1) {
        raw_utf8.resize((size_t)u8_len - 1);
        WideCharToMultiByte(CP_UTF8, 0, wtext, -1, &raw_utf8[0], u8_len, NULL, NULL);
    }

    GlobalUnlock(h_data);
    CloseClipboard();

    std::string normalized = normalize_to_lf(raw_utf8);

    // If OS clipboard still holds what Wim last placed there, preserve exact linewise metadata
    if (!g_last_synced_os_text.empty() && normalized == g_last_synced_os_text) {
        return g_internal_clip;
    }

    // External clipboard content: treat trailing newline as linewise
    clipboard_data_t ext;
    if (!normalized.empty() && normalized.back() == '\n') {
        ext.is_linewise = true;
        normalized.pop_back();
    } else {
        ext.is_linewise = false;
    }
    ext.text = normalized;
    return ext;
}

