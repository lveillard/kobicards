#include "kc_icons.h"

#include <stddef.h>

#define B {127, 127}

/* A pinned, Kobo-sized subset adapted from Tabler Icons' 24x24 outline set. */
static const KcIconPoint back[] = {
    {5, 12}, {19, 12}, B, {5, 12}, {11, 6}, B,
    {5, 12}, {11, 18}, B, B};
static const KcIconPoint exit_icon[] = {
    {14, 8}, {14, 6}, {12, 4}, {5, 4}, {3, 6}, {3, 18}, {5, 20},
    {12, 20}, {14, 18}, {14, 16}, B,
    {9, 12}, {21, 12}, {18, 9}, B, {21, 12}, {18, 15}, B, B};
static const KcIconPoint deck[] = {
    {5, 5}, {17, 5}, {17, 19}, {5, 19}, {5, 5}, B,
    {9, 5}, {9, 3}, {21, 3}, {21, 17}, {17, 17}, B, B};
static const KcIconPoint study[] = {
    {7, 4}, {19, 12}, {7, 20}, {7, 4}, B, B};
static const KcIconPoint explore[] = {
    {10, 4}, {14, 5}, {17, 8}, {18, 12}, {17, 16}, {14, 19},
    {10, 20}, {6, 19}, {3, 16}, {2, 12}, {3, 8}, {6, 5}, {10, 4}, B,
    {16, 18}, {21, 23}, B, B};
static const KcIconPoint settings[] = {
    {4, 6}, {10, 6}, B, {14, 6}, {20, 6}, B, {12, 4}, {12, 8}, B,
    {4, 12}, {6, 12}, B, {10, 12}, {20, 12}, B, {8, 10}, {8, 14}, B,
    {4, 18}, {14, 18}, B, {18, 18}, {20, 18}, B, {16, 16}, {16, 20}, B, B};
static const KcIconPoint edit[] = {
    {12, 5}, {5, 5}, {3, 7}, {3, 19}, {5, 21}, {17, 21}, {19, 19},
    {19, 12}, B, {9, 17}, {10, 13}, {17, 6}, {20, 9}, {13, 16},
    {9, 17}, B, {17, 6}, {18, 5}, {21, 8}, {20, 9}, B, B};
static const KcIconPoint add[] = {
    {12, 5}, {12, 19}, B, {5, 12}, {19, 12}, B, B};
static const KcIconPoint check[] = {{5, 12}, {10, 17}, {20, 7}, B, B};
static const KcIconPoint pen[] = {
    {4, 20}, {8, 19}, {19, 8}, {16, 5}, {5, 16}, {4, 20}, B,
    {14, 7}, {17, 10}, B, B};
static const KcIconPoint keyboard[] = {
    {3, 6}, {21, 6}, {21, 18}, {3, 18}, {3, 6}, B,
    {6, 10}, {7, 10}, B, {10, 10}, {11, 10}, B,
    {14, 10}, {15, 10}, B, {18, 10}, {19, 10}, B,
    {6, 14}, {7, 14}, B, {10, 14}, {17, 14}, B, B};

const KcIconPoint *kc_icon_points(UiIcon icon) {
  static const KcIconPoint *const icons[ICON_COUNT] = {
      NULL, back, exit_icon, deck, study, explore, settings,
      edit, add, check, pen, keyboard};
  return icon > ICON_NONE && icon < ICON_COUNT ? icons[icon] : NULL;
}

#undef B
