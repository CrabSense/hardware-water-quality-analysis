"""Fail-closed compatibility patch for pinned USB_Stream + Arduino IDF 4.4."""
import re

INCLUDE = '#include <stdint.h>'
VERSION = '#include "esp_idf_version.h"'
FIELD = '    size_t usb_host_header_size;'
GUARD = '#if ESP_IDF_VERSION_MAJOR == 4 && ESP_IDF_VERSION_MINOR == 4'
BLOCK = GUARD + '\n' + FIELD + '\n#endif'
CLIENT = re.compile(r'^    void \*usb_host_client;[^\n]*\n(?=    bool usb_host_inflight;)', re.M)

def patch_header(source):
    if source.count('usb_host_header_size'):
        if (source.count('usb_host_header_size') == 1
                and source.count(VERSION) == 1 and source.count(BLOCK) == 1
                and re.search(r'^    void \*usb_host_client;[^\n]*\n' + re.escape(BLOCK)
                              + r'\n    bool usb_host_inflight;', source, re.M)):
            return source
        raise ValueError('unexpected USB_Stream URB layout; inspect dependency')
    if source.count(INCLUDE) != 1 or VERSION in source or len(CLIENT.findall(source)) != 1:
        raise ValueError('unexpected USB_Stream header; inspect pinned dependency')
    return CLIENT.sub(lambda m: m.group(0) + BLOCK + '\n',
                      source.replace(INCLUDE, INCLUDE + '\n' + VERSION), count=1)
