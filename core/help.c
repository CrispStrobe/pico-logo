//
//  Pico Logo
//  Copyright 2026 Blair Leduc. See LICENSE for details.
//
//  Help system: binary search over sorted help entries.
//

#include "help.h"
#include <stddef.h>
#include <strings.h>

bool help_check_sorted(void)
{
    for (int i = 1; i < help_entry_count; i++)
    {
        if (strcasecmp(help_entries[i - 1].name, help_entries[i].name) >= 0)
        {
            return false;
        }
    }
    return true;
}

bool help_contains_nocase(const char *haystack, const char *needle)
{
    if (!haystack || !needle || !needle[0])
    {
        return false;
    }

    size_t nlen = 0;
    while (needle[nlen]) nlen++;

    for (const char *h = haystack; *h; h++)
    {
        if (strncasecmp(h, needle, nlen) == 0)
        {
            return true;
        }
    }
    return false;
}

const char *help_lookup(const char *name)
{
#ifdef CRISPLIB_LOGO_CRC8
    if (strcasecmp(name, "crispcrc8") == 0)
        return "crispcrc8 :state :octet\n"
               "Update CRC-8/SMBUS with one byte. Start at zero.\n"
               "Both inputs must be integers from 0 to 255.\n"
               "Invalid numeric inputs report -1.\n";
#endif
    int lo = 0;
    int hi = help_entry_count - 1;

    while (lo <= hi) {
        int mid = lo + (hi - lo) / 2;
        int cmp = strcasecmp(name, help_entries[mid].name);
        if (cmp == 0) {
            return help_entries[mid].text;
        } else if (cmp < 0) {
            hi = mid - 1;
        } else {
            lo = mid + 1;
        }
    }

    return NULL;
}
