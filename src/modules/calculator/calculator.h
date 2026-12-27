#pragma once
#ifdef ARDUINO
#include <Arduino.h>
#endif
#include "expr_parser.h"

/*
 * Scientific calculator + grapher for 3-button devices (M5StickC Plus2).
 *
 * Buttons (Bruce globals):
 *   PrevPress  = UP / scroll up / change sign
 *   NextPress  = DOWN / scroll down / confirm digit
 *   SelPress   = SELECT (enter / confirm)
 *   EscPress   = Back / clear
 *
 * Calculator mode:
 *   - Soft keyboard grid displayed on screen
 *   - UP/DOWN scroll through keys, SEL inserts character
 *   - Long SEL = evaluate
 *
 * Graph mode:
 *   - Plots y = f(x) across the screen
 *   - UP = zoom in, DOWN = zoom out, SEL = pan right, Prev = pan left
 */

#ifdef ARDUINO
void calculator_run();
#endif
