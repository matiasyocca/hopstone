/*
 * SPDX-FileCopyrightText: 2026 M5Stack Technology CO LTD
 *
 * SPDX-License-Identifier: MIT
 */



#pragma once

#include <cstdint>

namespace view {

// some font constants
constexpr const char* ICON_FOLDER           = "\uE24A";
constexpr const char* ICON_FILE             = "\uE230";
constexpr const char* ICON_CHECK_SQUARE     = "\uE186";
constexpr const char* ICON_CHECK_CIRCLE     = "\uE184";
constexpr const char* ICON_X_CIRCLE         = "\uE4F8";
constexpr const char* ICON_WARNING          = "\uE4E0";
constexpr const char* ICON_PROHIBIT         = "\uE3DE";
constexpr const char* ICON_ARROW_UP         = "\uE01E";
constexpr const char* ICON_PHONE            = "\uE1E0";
constexpr const char* ICON_TABLET           = "\uE1E6";
constexpr const char* ICON_LAPTOP           = "\uE586";
constexpr const char* ICON_DEVICES          = "\uEBA4";
constexpr const char* ICON_BLUETOOTH        = "\uE0DA";
constexpr const char* ICON_BLUETOOTH_OFF    = "\uE0DE";
constexpr const char* ICON_SEND             = "\uE398";
constexpr const char* ICON_RECEIVE          = "\uE20C";
constexpr const char* ICON_SETTINGS         = "\uE272";
constexpr const char* ICON_MOON             = "\uE330";
constexpr const char* ICON_NAME             = "\uE6F6";
constexpr const char* ICON_LINK             = "\uE2E2";
constexpr const char* ICON_TEXT             = "\uE23A";
constexpr const char* ICON_BROADCAST        = "\uE0F2";
constexpr const char* ICON_HOURGLASS        = "\uE2B2";
constexpr const char* ICON_WIFI_NONE        = "\uE4F2";
constexpr const char* ICON_WIFI_LOW         = "\uE4EC";
constexpr const char* ICON_WIFI_MEDIUM      = "\uE4EE";
constexpr const char* ICON_WIFI_HIGH        = "\uE4EA";
constexpr const char* ICON_ETHERNET         = "\uEDDE";
constexpr const char* ICON_BAT_FULL         = "\uE7C4";
constexpr const char* ICON_BAT_HIGH         = "\uE7C2";
constexpr const char* ICON_BAT_MEDIUM       = "\uE7C0";
constexpr const char* ICON_BAT_LOW          = "\uE7BE";
constexpr const char* ICON_BAT_EMPTY        = "\uE7C6";
constexpr const char* ICON_BAT_CHARGING     = "\uE0BC";

// Corners of buttons, boxes, panels and the progress bar.
constexpr int32_t kControlRadius = 2;

namespace color {

// The colours of design/tokens.json. docs/PROJECT.md says which constant is which token.
namespace light {
constexpr uint32_t kPrimary      = 0x6b1f54;
constexpr uint32_t kInfo         = 0x6b1f54;
constexpr uint32_t kSuccess      = 0x0b6b4a;
constexpr uint32_t kWarning      = 0x8f4e00;
constexpr uint32_t kError        = 0xb3261e;
constexpr uint32_t kBody         = 0xffffff;
constexpr uint32_t kCard         = 0xffffff;
constexpr uint32_t kAction       = 0xf6f1f4;
constexpr uint32_t kButton       = 0xf1eaee;
constexpr uint32_t kBorder       = 0xdccfd6;
constexpr uint32_t kTextPrimary  = 0x24101e;
constexpr uint32_t kTextDisabled = 0xb5a8af;
constexpr uint32_t kTextMuted    = 0x6a5863;
constexpr uint32_t kSelection    = 0xffc42e;
constexpr uint32_t kOnSelection  = 0x24101e;
constexpr uint32_t kEdge         = 0x8a7882;
constexpr uint32_t kBrand        = 0x3a1230;
constexpr uint32_t kOnBrand      = 0xffffff;
} // namespace light

namespace dark {
constexpr uint32_t kPrimary      = 0xffc42e;
constexpr uint32_t kInfo         = 0xffc42e;
constexpr uint32_t kSuccess      = 0x6fd6a6;
constexpr uint32_t kWarning      = 0xffb067;
constexpr uint32_t kError        = 0xff9a8f;
constexpr uint32_t kBody         = 0x180e15;
constexpr uint32_t kCard         = 0x21151d;
constexpr uint32_t kAction       = 0x120a10;
constexpr uint32_t kButton       = 0x2c1d27;
constexpr uint32_t kBorder       = 0x4a3843;
constexpr uint32_t kTextPrimary  = 0xf6eef2;
constexpr uint32_t kTextDisabled = 0x6f5f69;
constexpr uint32_t kTextMuted    = 0xb9a7b1;
constexpr uint32_t kSelection    = 0xffc42e;
constexpr uint32_t kOnSelection  = 0x24101e;
constexpr uint32_t kEdge         = 0x8f7b87;
constexpr uint32_t kBrand        = 0x4a1a3e;
constexpr uint32_t kOnBrand      = 0xffffff;
} // namespace dark

} // namespace color

} // namespace view
