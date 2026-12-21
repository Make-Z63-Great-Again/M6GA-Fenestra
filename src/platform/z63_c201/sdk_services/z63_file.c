#include "z63_file.h"

int z63_svc_file_path_allowed(const char *name, uint32_t name_bytes)
{
    if (!name || !name_bytes)
        return 0;
    uint32_t len = 0u;
    while (len < name_bytes && name[len])
        ++len;
    if (!len)
        return 0;
    /* Any drive letter or leading separator escapes the relative rule. */
    if (name[0] == '\\' || name[0] == '/' || (len >= 2u && name[1] == ':'))
        return 0;
    for (uint32_t i = 0u; i < len; ++i) {
        unsigned char c = (unsigned char)name[i];
        if (c < 0x20u || c == 0x7fu || c == ':' || c == '*' || c == '?' ||
            c == '"' || c == '<' || c == '>' || c == '|')
            return 0;
    }
    /* Reject "." / ".." path segments; the provider re-checks this. */
    uint32_t seg = 0u;
    for (uint32_t i = 0u; i <= len; ++i) {
        if (i < len && name[i] != '\\' && name[i] != '/')
            continue;
        uint32_t seg_len = i - seg;
        if (!seg_len)
            return 0;
        if (seg_len == 1u && name[seg] == '.')
            return 0;
        if (seg_len == 2u && name[seg] == '.' && name[seg + 1u] == '.')
            return 0;
        seg = i + 1u;
    }
    return 1;
}
