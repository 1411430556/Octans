#ifndef OCTANS_FB_FMT_H
#define OCTANS_FB_FMT_H

/*
 * Pure, allocation-free formatting helpers shared by the feedback UI, the
 * Feishu payload builder, and unit tests. C11 and C++ compatible.
 */

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct fb_diag_summary {
    size_t ifaces;
    size_t marked;
    size_t bytes;
    unsigned long long ms;
    int truncated;
    int broad, focused;
} fb_diag_summary_t;

static inline size_t fb_json_char_cost(unsigned char c) {
    if (c == '"' || c == '\\') return 2u;
    if (c == '\n') return 2u;
    if (c == '\r') return 2u;
    if (c == '\t') return 2u;
    if (c == '\b') return 2u;
    if (c == '\f') return 2u;
    if (c < 0x20u) return 6u;
    return 1u;
}

static inline size_t fb_json_escaped_len(const char *s, size_t len) {
    if (!s) return 0;
    size_t total = 0;
    for (size_t i = 0; i < len; ++i) total += fb_json_char_cost((unsigned char)s[i]);
    return total;
}

/* JSON-escape bytes; returns bytes written (excluding NUL). Safe truncation. */
static inline size_t fb_json_escape(const char *in, size_t in_len, char *out, size_t cap) {
    if (!out || cap == 0) return 0;
    size_t pos = 0;
    static const char kHex[] = "0123456789abcdef";
    for (size_t i = 0; in && i < in_len; ++i) {
        unsigned char c = (unsigned char)in[i];
        if (c == '"' || c == '\\') {
            if (pos + 2u >= cap) break;
            out[pos++] = '\\';
            out[pos++] = (char)c;
        } else if (c == '\n') {
            if (pos + 2u >= cap) break;
            out[pos++] = '\\'; out[pos++] = 'n';
        } else if (c == '\r') {
            if (pos + 2u >= cap) break;
            out[pos++] = '\\'; out[pos++] = 'r';
        } else if (c == '\t') {
            if (pos + 2u >= cap) break;
            out[pos++] = '\\'; out[pos++] = 't';
        } else if (c == '\b') {
            if (pos + 2u >= cap) break;
            out[pos++] = '\\'; out[pos++] = 'b';
        } else if (c == '\f') {
            if (pos + 2u >= cap) break;
            out[pos++] = '\\'; out[pos++] = 'f';
        } else if (c < 0x20u) {
            if (pos + 6u >= cap) break;
            out[pos++] = '\\'; out[pos++] = 'u'; out[pos++] = '0'; out[pos++] = '0';
            out[pos++] = kHex[(c >> 4) & 0x0F];
            out[pos++] = kHex[c & 0x0F];
        } else {
            if (pos + 1u >= cap) break;
            out[pos++] = (char)c;
        }
    }
    out[pos] = '\0';
    return pos;
}

static inline int fb_is_unreserved(unsigned char c) {
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
           (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' || c == '~';
}

/* Percent-encode raw UTF-8 bytes (space -> %20). Returns written bytes. */
static inline size_t fb_url_encode(const char *in, size_t in_len, char *out, size_t cap) {
    if (!out || cap == 0) return 0;
    static const char kHex[] = "0123456789ABCDEF";
    size_t pos = 0;
    for (size_t i = 0; in && i < in_len; ++i) {
        unsigned char c = (unsigned char)in[i];
        if (fb_is_unreserved(c)) {
            if (pos + 1u >= cap) break;
            out[pos++] = (char)c;
        } else {
            if (pos + 3u >= cap) break;
            out[pos++] = '%';
            out[pos++] = kHex[(c >> 4) & 0x0F];
            out[pos++] = kHex[c & 0x0F];
        }
    }
    out[pos] = '\0';
    return pos;
}

static inline size_t fb_base64_encoded_len(size_t n) {
    return ((n + 2u) / 3u) * 4u;
}

static inline size_t fb_base64_encode(const uint8_t *in, size_t len, char *out, size_t cap) {
    if (!out || cap == 0) return 0;
    static const char kAlphabet[] =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    size_t pos = 0;
    size_t i = 0;
    while (i + 3u <= len) {
        if (pos + 4u >= cap) break;
        uint32_t v = ((uint32_t)in[i] << 16) | ((uint32_t)in[i + 1] << 8) | in[i + 2];
        out[pos++] = kAlphabet[(v >> 18) & 0x3F];
        out[pos++] = kAlphabet[(v >> 12) & 0x3F];
        out[pos++] = kAlphabet[(v >> 6) & 0x3F];
        out[pos++] = kAlphabet[v & 0x3F];
        i += 3u;
    }
    if (i < len) {
        uint32_t v = (uint32_t)in[i] << 16;
        if (i + 1u < len) v |= (uint32_t)in[i + 1] << 8;
        if (pos + 4u >= cap) { out[pos] = '\0'; return pos; }
        out[pos++] = kAlphabet[(v >> 18) & 0x3F];
        out[pos++] = kAlphabet[(v >> 12) & 0x3F];
        out[pos++] = (i + 1u < len) ? kAlphabet[(v >> 6) & 0x3F] : '=';
        out[pos++] = '=';
    }
    out[pos] = '\0';
    return pos;
}

static inline int fb_base64_value(char c) {
    if (c >= 'A' && c <= 'Z') return c - 'A';
    if (c >= 'a' && c <= 'z') return 26 + (c - 'a');
    if (c >= '0' && c <= '9') return 52 + (c - '0');
    if (c == '+') return 62;
    if (c == '/') return 63;
    return -1;
}

static inline int fb_base64_decode(const char *in, size_t len, uint8_t *out, size_t cap) {
    if (!in || !out) return -1;
    size_t pos = 0;
    uint32_t acc = 0;
    int bits = 0;
    for (size_t i = 0; i < len; ++i) {
        char c = in[i];
        if (c == '=' || c == '\r' || c == '\n' || c == ' ') continue;
        int v = fb_base64_value(c);
        if (v < 0) return -1;
        acc = (acc << 6) | (uint32_t)v;
        bits += 6;
        if (bits >= 8) {
            bits -= 8;
            if (pos >= cap) return -1;
            out[pos++] = (uint8_t)((acc >> bits) & 0xFFu);
        }
    }
    return (int)pos;
}

/* Crockford base32 ticket id: OC + YYMMDD + '-' + 4 chars. */
static inline size_t fb_ticket_format(int year, int month, int day, const uint8_t rnd[4],
                                      char out[16]) {
    static const char kCrockford[] = "0123456789ABCDEFGHJKMNPQRSTVWXYZ";
    if (!out) return 0;
    uint32_t v = 0;
    if (rnd) v = ((uint32_t)rnd[0] << 24) | ((uint32_t)rnd[1] << 16) |
                 ((uint32_t)rnd[2] << 8) | (uint32_t)rnd[3];
    v &= 0xFFFFFu;
    char tail[5];
    for (int i = 3; i >= 0; --i) {
        tail[i] = kCrockford[v & 31u];
        v >>= 5;
    }
    tail[4] = '\0';
    int n = snprintf(out, 16, "OC%02d%02d%02d-%s", year % 100, month, day, tail);
    if (n < 0) { out[0] = '\0'; return 0; }
    return (size_t)n;
}

static inline const char *fb_find_token(const char *line, const char *key, size_t key_len) {
    if (!line || !key) return NULL;
    for (const char *p = line; *p && *p != '\r' && *p != '\n'; ++p) {
        if (strncmp(p, key, key_len) == 0) return p + key_len;
    }
    return NULL;
}

/* Parse the machine-readable first line of a diagnostic report. */
static inline int fb_parse_diag_summary(const char *report, fb_diag_summary_t *out) {
    if (!report || !out) return -1;
    memset(out, 0, sizeof(*out));
    out->bytes = strlen(report);
    const char *eol = strchr(report, '\n');
    size_t line_len = eol ? (size_t)(eol - report) : strlen(report);
    if (line_len < 18u || (strncmp(report, "#OCTANS-DIAG v1 ", 16u) != 0 &&
                          strncmp(report, "#OCTANS-DIAG v2 ", 16u) != 0)) return -1;

    const char *p = NULL;
    if ((p = fb_find_token(report, " ifaces=", 8u)) != NULL) out->ifaces = (size_t)strtoull(p, NULL, 10);
    if ((p = fb_find_token(report, " marked=", 8u)) != NULL) out->marked = (size_t)strtoull(p, NULL, 10);
    if ((p = fb_find_token(report, " ms=", 4u)) != NULL) out->ms = strtoull(p, NULL, 10);
    if ((p = fb_find_token(report, " trunc=", 7u)) != NULL) out->truncated = (*p == '1');
    if ((p = fb_find_token(report, " focused=", 9u)) != NULL) out->focused = (*p == '1');
    if ((p = fb_find_token(report, " broad=", 7u)) != NULL) out->broad = (*p == '1');
    return 0;
}

static inline size_t fb_utf8_char_len(unsigned char lead) {
    if (lead < 0x80u) return 1u;
    if ((lead & 0xE0u) == 0xC0u) return 2u;
    if ((lead & 0xF0u) == 0xE0u) return 3u;
    if ((lead & 0xF8u) == 0xF0u) return 4u;
    return 1u;
}

/*
 * Split UTF-8 text on line boundaries so every chunk's JSON-escaped size is
 * <= budget. `parts` is a contiguous buffer of max_parts * part_cap bytes.
 * Returns the number of chunks written.
 */
static inline size_t fb_split_lines(const char *text, size_t len, size_t budget,
                                    char *parts, size_t part_cap, size_t max_parts,
                                    size_t *out_lens, int *truncated) {
    if (truncated) *truncated = 0;
    if (!text || !parts || part_cap == 0 || max_parts == 0 || budget == 0) return 0;
    if (part_cap <= budget) budget = (part_cap > 1u) ? (part_cap - 1u) : 1u;

    size_t count = 0;
    size_t part_len = 0;
    size_t escaped = 0;
    char *cur = parts;

    #define FB_FLUSH_PART() do { \
        if (part_len > 0 && count < max_parts) { \
            cur[part_len] = '\0'; \
            if (out_lens) out_lens[count] = part_len; \
            ++count; \
            cur = parts + count * part_cap; \
            part_len = 0; \
            escaped = 0; \
        } else if (part_len > 0) { \
            if (truncated) *truncated = 1; \
            part_len = 0; escaped = 0; \
        } \
    } while (0)

    size_t i = 0;
    while (i < len && count < max_parts) {
        /* Determine the next line (including its newline). */
        size_t line_end = i;
        while (line_end < len && text[line_end] != '\n') ++line_end;
        if (line_end < len) ++line_end;
        size_t line_len = line_end - i;
        size_t line_cost = fb_json_escaped_len(text + i, line_len);

        if (escaped + line_cost <= budget) {
            if (part_len + line_len < part_cap) {
                memcpy(cur + part_len, text + i, line_len);
                part_len += line_len;
                escaped += line_cost;
            } else {
                FB_FLUSH_PART();
                continue;
            }
            i = line_end;
        } else if (part_len == 0) {
            /* A single line exceeds the budget: hard-split on UTF-8 boundaries. */
            size_t j = i;
            size_t taken = 0;
            while (j < len) {
                size_t clen = fb_utf8_char_len((unsigned char)text[j]);
                if (j + clen > len) clen = len - j;
                size_t cost = fb_json_escaped_len(text + j, clen);
                if (escaped + cost > budget) break;
                if (taken + clen >= part_cap) break;
                escaped += cost;
                taken += clen;
                j += clen;
            }
            if (taken == 0) {
                /* Never split inside one char; take it anyway. */
                size_t clen = fb_utf8_char_len((unsigned char)text[i]);
                if (i + clen > len) clen = len - i;
                taken = clen;
                escaped = fb_json_escaped_len(text + i, clen);
            }
            memcpy(cur, text + i, taken);
            part_len = taken;
            i += taken;
            FB_FLUSH_PART();
        } else {
            FB_FLUSH_PART();
        }
    }
    FB_FLUSH_PART();
    #undef FB_FLUSH_PART

    if (i < len) {
        if (truncated) *truncated = 1;
    }
    return count;
}

#define FB_GITHUB_URL_CAP 16384u
#define FB_GITHUB_URL_MAX 7000u

static inline int fb_url_append(char *out, size_t cap, size_t *pos, const char *text) {
    if (!out || !pos || !text || *pos >= cap) return -1;
    size_t n = strlen(text);
    if (n >= cap - *pos) return -1;
    memcpy(out + *pos, text, n + 1u);
    *pos += n;
    return 0;
}

/* Deduct the encoded length from a budget without overflowing size_t. */
static inline int fb_url_measure(const char *text, size_t len, size_t *remaining) {
    if (!text && len != 0) return -1;
    for (size_t i = 0; i < len; ++i) {
        size_t cost = fb_is_unreserved((unsigned char)text[i]) ? 1u : 3u;
        if (cost > *remaining) return -1;
        *remaining -= cost;
    }
    return 0;
}

static inline int fb_url_append_encoded(char *out, size_t cap, size_t *pos,
                                        const char *text, size_t text_len) {
    if (!out || !pos || *pos >= cap) return -1;
    size_t remaining = cap - *pos - 1u;
    if (fb_url_measure(text, text_len, &remaining) != 0) return -1;
    *pos += fb_url_encode(text, text_len, out + *pos, cap - *pos);
    return 0;
}

static inline const char *fb_github_connection_label(int conn) {
    switch (conn) {
        case 1: return "2.4G 接收器";
        case 2: return "蓝牙";
        case 3: return "有线";
        default: return "";
    }
}

/*
 * Open the device request form for new devices. Bugs and ideas use title/body.
 * Returns 0 on success, -1 for invalid inputs or insufficient capacity, and
 * -2 for a URL exceeding FB_GITHUB_URL_MAX. Diagnostics stay on the clipboard.
 */
static inline int fb_build_github_url(int kind,
                                      const char *brand, const char *model,
                                      const char *conn_label, int official_battery_visible,
                                      const char *idea_title, const char *desc, const char *app_env,
                                      char *out, size_t cap) {
    if (!out || cap == 0) return -1;
    out[0] = '\0';
    if (kind < 0 || kind > 2) return -1;
    if (kind == 2 && (!idea_title || !idea_title[strspn(idea_title, " \t\r\n")] ||
                      strpbrk(idea_title, "\r\n"))) return -1;

    static const char base[] = "https://github.com/s0ng1v/Octans/issues/new?";
    const char *prefix = kind == 0 ? "template=device_request.yml&title=" : "title=";
    const char *tag = kind == 0 ? "[Device] " : (kind == 1 ? "[Bug] " : "[Idea] ");
    if (!brand) brand = "";
    if (!model) model = "";
    if (!desc) desc = "";
    if (!app_env) app_env = "";
    if (!conn_label) conn_label = "";
    const char *battery = official_battery_visible ? "是 / Yes" : "未确认 / Not confirmed";
    const char *title[] = { tag, kind == 2 ? idea_title : brand,
                           kind == 2 ? "" : " ", kind == 2 ? "" : model };
    size_t title_lens[] = { strlen(tag), strlen(title[1]),
                            strlen(title[2]), strlen(title[3]) };

    /* Each key is a literal separator. An empty key continues the current
     * value. Only values are percent-encoded, including user-entered '&'. */
    struct fb_query_part { const char *key; const char *value; };
    /* The reporter supplies device type, connection and notes on GitHub. */
    const struct fb_query_part device[] = {
        { "&brand=", brand }, { "&model=", model }
    };
    const struct fb_query_part bug[] = {
        { "&body=", "**类型 / Type**: 问题反馈 / Bug report" },
        { "", "\n\n**品牌 / Brand**: " }, { "", brand },
        { "", "\n\n**型号 / Model**: " }, { "", model },
        { "", "\n\n**连接方式 / Connection**: " }, { "", conn_label },
        { "", "\n\n**官方驱动或系统蓝牙显示电量 / Battery shown by official software or Windows Bluetooth**: " },
        { "", battery },
        { "", "\n\n**App 版本与系统 / Version & OS**: " }, { "", app_env },
        { "", "\n\n## 描述 / Description\n\n" }, { "", desc },
        { "", "\n\n## 设备诊断 / Device Diagnostics\n\n"
              "请在下方粘贴设备诊断（Ctrl+V），长报告请附 .txt 文件。 / Paste the device diagnostics below (Ctrl+V) or attach a large report as a .txt file.\n\n" }
    };
    const struct fb_query_part idea[] = { { "&body=", desc } };
    const struct fb_query_part *parts = kind == 0 ? device : kind == 1 ? bug : idea;
    size_t count = kind == 0 ? sizeof(device) / sizeof(device[0])
                 : kind == 1 ? sizeof(bug) / sizeof(bug[0]) : sizeof(idea) / sizeof(idea[0]);

    size_t remaining = FB_GITHUB_URL_MAX - (sizeof(base) - 1u) - strlen(prefix);
    for (size_t i = 0; i < sizeof(title) / sizeof(title[0]); ++i) {
        if (fb_url_measure(title[i], title_lens[i], &remaining) != 0) return -2;
    }
    for (size_t i = 0; i < count; ++i) {
        size_t n = strlen(parts[i].key);
        if (n > remaining) return -2;
        remaining -= n;
        if (fb_url_measure(parts[i].value, strlen(parts[i].value), &remaining) != 0) return -2;
    }
    if (FB_GITHUB_URL_MAX - remaining >= cap) return -1;

    size_t pos = 0;
    fb_url_append(out, cap, &pos, base);
    fb_url_append(out, cap, &pos, prefix);
    for (size_t i = 0; i < sizeof(title) / sizeof(title[0]); ++i) {
        fb_url_append_encoded(out, cap, &pos, title[i], title_lens[i]);
    }
    for (size_t i = 0; i < count; ++i) {
        fb_url_append(out, cap, &pos, parts[i].key);
        fb_url_append_encoded(out, cap, &pos, parts[i].value, strlen(parts[i].value));
    }
    return 0;
}

/* Client-side rate limit: at least 90 s between submissions and 8 per day. */
static inline int fb_rate_limited(uint64_t last_unix, int count_today,
                                  uint32_t last_day, uint32_t today,
                                  uint64_t now_unix) {
    if (last_day == today && count_today >= 8) return 1;
    if (last_unix > 0 && now_unix >= last_unix && (now_unix - last_unix) < 90ull) return 1;
    return 0;
}

#ifdef __cplusplus
}
#endif

#endif /* OCTANS_FB_FMT_H */
