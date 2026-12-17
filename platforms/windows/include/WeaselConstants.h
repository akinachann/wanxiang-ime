#pragma once

#define WEASEL_CODE_NAME "wanxiang-ime-windows"
#define WANXIANG_PRODUCT_NAME "Wanxiang Pinyin"
#define WANXIANG_CLSID_TEXT_SERVICE {0xcb0b825b, 0x73f3, 0x5ba8, {0x8b, 0xdd, 0x16, 0x54, 0x2f, 0x39, 0x8d, 0x0d}}
#define WANXIANG_GUID_PROFILE {0xcdbc08d6, 0xf015, 0x5bd5, {0x8d, 0x83, 0x64, 0x1e, 0x58, 0xf0, 0x1d, 0x3d}}
#define WEASEL_REG_KEY L"Software\\Wanxiang\\IME"
#define RIME_REG_KEY L"Software\\Wanxiang"

#define STRINGIZE(x) #x
#define VERSION_STR(x) STRINGIZE(x)
#define WEASEL_VERSION VERSION_STR(VERSION_MAJOR.VERSION_MINOR.VERSION_PATCH)
#define WEASEL_PRODUCT_VERSION VERSION_STR(PRODUCT_VERSION)
