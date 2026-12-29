/*
 * SPDX-FileCopyrightText: 2026 Hopstone contributors
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */

#include "evdev_keymap.h"

#if defined(__linux__)

#include "linux_input.h"

#include "lvgl.h"

#include <linux/input-event-codes.h>

#include <utility>

namespace platform {
namespace {

struct Characters {
    uint16_t code;
    char plain;
    char shifted;
};

constexpr std::array<Characters, 48> kUsLayout = {{
    {KEY_1, '1', '!'},          {KEY_2, '2', '@'},           {KEY_3, '3', '#'},
    {KEY_4, '4', '$'},          {KEY_5, '5', '%'},           {KEY_6, '6', '^'},
    {KEY_7, '7', '&'},          {KEY_8, '8', '*'},           {KEY_9, '9', '('},
    {KEY_0, '0', ')'},          {KEY_MINUS, '-', '_'},       {KEY_EQUAL, '=', '+'},
    {KEY_Q, 'q', 'Q'},          {KEY_W, 'w', 'W'},           {KEY_E, 'e', 'E'},
    {KEY_R, 'r', 'R'},          {KEY_T, 't', 'T'},           {KEY_Y, 'y', 'Y'},
    {KEY_U, 'u', 'U'},          {KEY_I, 'i', 'I'},           {KEY_O, 'o', 'O'},
    {KEY_P, 'p', 'P'},          {KEY_LEFTBRACE, '[', '{'},   {KEY_RIGHTBRACE, ']', '}'},
    {KEY_A, 'a', 'A'},          {KEY_S, 's', 'S'},           {KEY_D, 'd', 'D'},
    {KEY_F, 'f', 'F'},          {KEY_G, 'g', 'G'},           {KEY_H, 'h', 'H'},
    {KEY_J, 'j', 'J'},          {KEY_K, 'k', 'K'},           {KEY_L, 'l', 'L'},
    {KEY_SEMICOLON, ';', ':'},  {KEY_APOSTROPHE, '\'', '"'}, {KEY_GRAVE, '`', '~'},
    {KEY_BACKSLASH, '\\', '|'}, {KEY_Z, 'z', 'Z'},           {KEY_X, 'x', 'X'},
    {KEY_C, 'c', 'C'},          {KEY_V, 'v', 'V'},           {KEY_B, 'b', 'B'},
    {KEY_N, 'n', 'N'},          {KEY_M, 'm', 'M'},           {KEY_COMMA, ',', '<'},
    {KEY_DOT, '.', '>'},        {KEY_SLASH, '/', '?'},       {KEY_SPACE, ' ', ' '},
}};

// From default_keymap in M5CardputerZero-UserDemo (cp0_keyboard_keymap.c, MIT).
// The codes clash with ordinary ones: 51 is '&' here and ',' on a USB keyboard.
constexpr std::array<std::pair<uint16_t, char>, 32> kBuiltInSymbols = {{
    {26, '!'}, {27, '@'}, {39, '#'},  {40, '$'}, {41, '%'}, {43, '^'}, {51, '&'},  {52, '*'},
    {53, '('}, {94, ')'}, {55, '~'},  {69, '`'}, {70, '_'}, {71, '-'}, {72, '+'},  {73, '='},
    {74, '['}, {75, ']'}, {76, '{'},  {77, '}'}, {79, ';'}, {80, ':'}, {81, '\''}, {82, '"'},
    {83, '<'}, {85, '>'}, {86, '\\'}, {89, '|'}, {90, ','}, {91, '.'}, {92, '/'},  {93, '?'},
}};

} // namespace

EvdevKeymap::EvdevKeymap(bool built_in) : built_in_(built_in) {
}

uint32_t EvdevKeymap::translate(uint16_t code, bool pressed) {
    if (code == KEY_LEFTSHIFT || code == KEY_RIGHTSHIFT) {
        shift_ = pressed;
        return 0;
    }
    if (code >= held_.size()) {
        return 0;
    }
    if (!pressed) {
        return std::exchange(held_[code], 0);
    }
    return held_[code] = lookup(code);
}

uint32_t EvdevKeymap::lookup(uint16_t code) const {
    if (built_in_) {
        for (const auto& [symbol_code, character] : kBuiltInSymbols) {
            if (symbol_code == code) {
                return static_cast<uint32_t>(character);
            }
        }
    }
    switch (code) {
    case KEY_ESC:
        return LV_KEY_ESC;
    case KEY_ENTER:
    case KEY_KPENTER:
        return LV_KEY_ENTER;
    case KEY_BACKSPACE:
        return LV_KEY_BACKSPACE;
    case KEY_DELETE:
        return LV_KEY_DEL;
    case KEY_UP:
        return LV_KEY_UP;
    case KEY_DOWN:
        return LV_KEY_DOWN;
    case KEY_LEFT:
        return LV_KEY_LEFT;
    case KEY_RIGHT:
        return LV_KEY_RIGHT;
    case KEY_HOME:
        return LV_KEY_HOME;
    case KEY_END:
        return LV_KEY_END;
    case KEY_PAGEUP:
        return LV_KEY_PREV;
    case KEY_PAGEDOWN:
    case KEY_TAB:
        return LV_KEY_NEXT;
    case KEY_SYSRQ:
        return kKeyPrintScreen;
    case KEY_HELP:
        return kKeyHelp;
    default:
        break;
    }
    for (const auto& entry : kUsLayout) {
        if (entry.code == code) {
            return static_cast<uint32_t>(shift_ ? entry.shifted : entry.plain);
        }
    }
    return 0;
}

} // namespace platform

#endif
