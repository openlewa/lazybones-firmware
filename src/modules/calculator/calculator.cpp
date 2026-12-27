#ifdef ARDUINO
#include "calculator.h"
#include "core/display.h"
#include "core/mykeyboard.h"
#include "core/settings.h"
#include "core/configPins.h"
#include <globals.h>

/*
 * Key layout: rows × cols grid. Each entry is either a character to append,
 * a special token (CMD_*), or a function call string like "sin(".
 */

static const int COLS = 5;

struct CalcKey {
    const char *label;  // display label
    const char *insert; // what to append to expression (nullptr = use label)
    int action;         // 0 = insert, 1 = CMD_BACKSPACE, 2 = CMD_CLEAR, 3 = CMD_EVAL,
                        // 4 = CMD_GRAPH, 5 = CMD_MODE, 6 = CMD_SIGN
};

static const CalcKey KEYS[] = {
    // Row 0 – numbers + eval
    {"7",    "7",     0}, {"8",    "8",     0}, {"9",    "9",     0}, {"/",   "/",     0}, {"DEL",  nullptr, 1},
    // Row 1
    {"4",    "4",     0}, {"5",    "5",     0}, {"6",    "6",     0}, {"*",   "*",     0}, {"CLR",  nullptr, 2},
    // Row 2
    {"1",    "1",     0}, {"2",    "2",     0}, {"3",    "3",     0}, {"-",   "-",     0}, {"ANS",  nullptr, 7},
    // Row 3
    {"0",    "0",     0}, {".",    ".",     0}, {"(",    "(",     0}, {"+",   "+",     0}, {"=",    nullptr, 3},
    // Row 4
    {"^",    "^",     0}, {")",    ")",     0}, {"pi",   "pi",    0}, {"e",   "e",     0}, {"+-",   nullptr, 6},
    // Row 5 – functions
    {"sin",  "sin(",  0}, {"cos",  "cos(",  0}, {"tan",  "tan(",  0}, {"log", "log(",  0}, {"ln",   "ln(",   0},
    // Row 6
    {"sqrt", "sqrt(", 0}, {"pow",  "pow(",  0}, {"abs",  "abs(",  0}, {"RAD", nullptr, 5}, {"GRF",  nullptr, 4},
};
static const int KEY_COUNT = sizeof(KEYS) / sizeof(KEYS[0]);
static const int ROWS = KEY_COUNT / COLS; // 7

static const int CELL_W = 240 / COLS; // 48
static const int CELL_H = 14;
static const int EXPR_Y  = 14;  // y for expression line
static const int RESULT_Y = 26; // y for result line
static const int GRID_Y  = 42;  // y where key grid starts

static String  g_expr  = "";
static String  g_result = "";
static double  g_ans   = 0.0;
static int     g_sel   = 0;    // currently highlighted key index
static bool    g_graphMode = false;
static bool    g_degMode   = false;

// --- Graphing state ---
static String  g_graphExpr = "";
static double  g_xMin = -6.28318530718; // -2pi
static double  g_xMax =  6.28318530718;
static double  g_yMin = -2.0;
static double  g_yMax =  2.0;

// -----------------------------------------------------------------------
static void drawCalcScreen() {
    tft.fillScreen(bruceConfig.bgColor);

    // Status / mode
    tft.setTextSize(1);
    tft.setTextColor(bruceConfig.priColor, bruceConfig.bgColor);
    String mode = g_degMode ? "DEG" : "RAD";
    tft.drawString(mode, 2, 2);
    tft.drawString("CALC", tftWidth - 28, 2);

    // Expression display
    tft.setTextSize(1);
    tft.setTextColor(bruceConfig.priColor, bruceConfig.bgColor);
    tft.drawString(g_expr.length() > 26 ? g_expr.substring(g_expr.length() - 26) : g_expr,
                   2, EXPR_Y);

    // Result display
    tft.setTextColor(TFT_CYAN, bruceConfig.bgColor);
    tft.drawString(g_result.length() > 26 ? g_result.substring(g_result.length() - 26) : g_result,
                   2, RESULT_Y);

    // Separator
    tft.drawLine(0, GRID_Y - 2, tftWidth, GRID_Y - 2, bruceConfig.priColor);

    // Key grid
    for (int i = 0; i < KEY_COUNT; i++) {
        int row = i / COLS;
        int col = i % COLS;
        int x = col * CELL_W;
        int y = GRID_Y + row * CELL_H;
        bool sel = (i == g_sel);

        uint16_t bg = sel ? bruceConfig.priColor : bruceConfig.bgColor;
        uint16_t fg = sel ? bruceConfig.bgColor : bruceConfig.priColor;

        tft.fillRect(x, y, CELL_W - 1, CELL_H - 1, bg);
        tft.setTextColor(fg, bg);
        tft.setTextSize(1);
        // Centre the label
        int lw = strlen(KEYS[i].label) * 6;
        tft.drawString(KEYS[i].label, x + (CELL_W - 1 - lw) / 2, y + 3);
    }
}

static void evaluate() {
    ExprParser parser;
    parser.setAngleMode(g_degMode ? ExprParser::DEG : ExprParser::RAD);
    parser.setVar("ans", g_ans);
    double result;
    std::string err;
    if (parser.evaluate(g_expr.c_str(), result, err)) {
        g_ans = result;
        // Format: use integer if possible
        if (std::isnan(result))       g_result = "NaN";
        else if (std::isinf(result))  g_result = result > 0 ? "Inf" : "-Inf";
        else if (result == std::floor(result) && std::fabs(result) < 1e15)
            g_result = String((long long)result);
        else
            g_result = String(result, 8);
    } else {
        g_result = "Err: " + String(err.c_str());
    }
}

// -----------------------------------------------------------------------
// Graphing
// -----------------------------------------------------------------------

static void drawGraph() {
    tft.fillScreen(bruceConfig.bgColor);
    tft.setTextSize(1);
    tft.setTextColor(bruceConfig.priColor, bruceConfig.bgColor);

    // Title / expression
    String title = g_graphExpr.length() > 20 ? g_graphExpr.substring(0, 20) : g_graphExpr;
    tft.drawString("y=" + title, 2, 2);

    const int gx = 0;
    const int gy = 14;
    const int gw = tftWidth;
    const int gh = tftHeight - gy - 12;

    // Draw axes
    // x-axis at y=0
    int y0screen = gy + (int)((g_yMax / (g_yMax - g_yMin)) * gh);
    if (y0screen >= gy && y0screen < gy + gh)
        tft.drawLine(gx, y0screen, gx + gw, y0screen, TFT_DARKGREY);
    // y-axis at x=0
    int x0screen = gx + (int)((-g_xMin / (g_xMax - g_xMin)) * gw);
    if (x0screen >= gx && x0screen < gx + gw)
        tft.drawLine(x0screen, gy, x0screen, gy + gh, TFT_DARKGREY);

    ExprParser parser;
    parser.setAngleMode(g_degMode ? ExprParser::DEG : ExprParser::RAD);
    parser.setVar("ans", g_ans);

    int prevPy = -9999;
    bool prevOk = false;
    for (int px = 0; px < gw; px++) {
        double x = g_xMin + (g_xMax - g_xMin) * px / (gw - 1);
        double y;
        std::string err;
        bool ok = parser.evaluateAt(g_graphExpr.c_str(), x, y, err);
        if (!ok || std::isnan(y) || std::isinf(y)) { prevOk = false; continue; }

        int py = gy + (int)((g_yMax - y) / (g_yMax - g_yMin) * gh);
        if (py >= gy && py < gy + gh) {
            if (prevOk && abs(py - prevPy) < gh) {
                tft.drawLine(px - 1, prevPy, px, py, bruceConfig.priColor);
            } else {
                tft.drawPixel(px, py, bruceConfig.priColor);
            }
            prevPy = py;
            prevOk = true;
        } else {
            prevOk = false;
        }
    }

    // Range labels
    tft.setTextColor(TFT_DARKGREY, bruceConfig.bgColor);
    tft.drawString(String(g_xMin, 1), gx, gy + gh + 2);
    tft.drawString(String(g_xMax, 1), gx + gw - 36, gy + gh + 2);
    tft.drawString("[UP/DN]=zoom [SEL]=panR", 0, tftHeight - 10);
}

static void graphMenu() {
    // Let the user enter a function expression via keyboard
    g_graphExpr = g_expr.length() > 0 ? g_expr : "sin(x)";
    g_graphExpr = keyboard(g_graphExpr, 60, "y=f(x): enter expression");
    if (g_graphExpr.length() == 0) return;

    g_graphMode = true;
    // Auto-fit y by sampling
    {
        ExprParser p;
        p.setAngleMode(g_degMode ? ExprParser::DEG : ExprParser::RAD);
        double ymin = 1e18, ymax = -1e18;
        for (int i = 0; i <= 100; i++) {
            double x = g_xMin + (g_xMax - g_xMin) * i / 100.0;
            double y; std::string err;
            if (p.evaluateAt(g_graphExpr.c_str(), x, y, err) && !std::isnan(y) && !std::isinf(y)) {
                if (y < ymin) ymin = y;
                if (y > ymax) ymax = y;
            }
        }
        if (ymin < ymax) {
            double pad = (ymax - ymin) * 0.1;
            g_yMin = ymin - pad;
            g_yMax = ymax + pad;
        } else {
            g_yMin = -2; g_yMax = 2;
        }
    }

    // Graph controls for 3-button device:
    // DOWN (NextPress)  = zoom out / pan right (depends on g_panMode)
    // UP  (PrevPress)   = zoom in  / pan left
    // SEL               = toggle pan/zoom mode
    // ESC               = exit
    bool g_panMode = false;

    while (!returnToMenu) {
        // Update label
        tft.setTextColor(g_panMode ? TFT_CYAN : TFT_YELLOW, bruceConfig.bgColor);
        int ly = tftHeight - 10;
        tft.fillRect(0, ly, tftWidth, 10, bruceConfig.bgColor);
        tft.drawString(g_panMode ? "[U/D]=pan [SEL]=zoom" : "[U/D]=zoom [SEL]=pan", 0, ly);

        drawGraph();
        delay(80);
        checkReboot();

        bool prevP = PrevPress; if (prevP) { PrevPress = false; }
        bool downP = NextPress; if (downP) { NextPress = false; }
        bool selP  = SelPress;  if (selP)  { SelPress = false; }
        bool escP  = EscPress;  if (escP)  { EscPress = false; }

        if (escP) break;
        if (selP) { g_panMode = !g_panMode; continue; }

        double xRange = g_xMax - g_xMin;
        double yRange = g_yMax - g_yMin;

        if (g_panMode) {
            if (prevP) { g_xMin -= xRange * 0.25; g_xMax -= xRange * 0.25; }
            if (downP) { g_xMin += xRange * 0.25; g_xMax += xRange * 0.25; }
        } else {
            if (prevP) {
                g_xMin += xRange * 0.25; g_xMax -= xRange * 0.25;
                g_yMin += yRange * 0.25; g_yMax -= yRange * 0.25;
            }
            if (downP) {
                g_xMin -= xRange * 0.5; g_xMax += xRange * 0.5;
                g_yMin -= yRange * 0.5; g_yMax += yRange * 0.5;
            }
        }
    }
    g_graphMode = false;
}

// -----------------------------------------------------------------------
// Main calculator run
// -----------------------------------------------------------------------

void calculator_run() {
    g_expr   = "";
    g_result = "";
    g_ans    = 0.0;
    g_sel    = 0;
    g_graphMode = false;

    drawCalcScreen();

    while (!returnToMenu) {
        delay(80);
        checkReboot();

        bool prevP = PrevPress; if (prevP) { PrevPress = false; }
        bool downP = NextPress; if (downP) { NextPress = false; }
        bool selP  = SelPress;  if (selP)  { SelPress = false; }
        bool escP  = EscPress;  if (escP)  { EscPress = false; }

        if (escP) {
            if (g_expr.length() > 0) { g_expr = ""; g_result = ""; drawCalcScreen(); }
            else break;
            continue;
        }

        if (prevP) {
            g_sel = (g_sel - 1 + KEY_COUNT) % KEY_COUNT;
            drawCalcScreen();
            continue;
        }
        if (downP) {
            g_sel = (g_sel + 1) % KEY_COUNT;
            drawCalcScreen();
            continue;
        }

        if (!selP) continue;

        const CalcKey &k = KEYS[g_sel];
        switch (k.action) {
            case 0: // insert
                g_expr += (k.insert ? k.insert : k.label);
                g_result = "";
                break;
            case 1: // backspace
                if (g_expr.length() > 0) g_expr.remove(g_expr.length() - 1);
                g_result = "";
                break;
            case 2: // clear
                g_expr = ""; g_result = "";
                break;
            case 3: // evaluate
                evaluate();
                break;
            case 4: // graph
                graphMenu();
                break;
            case 5: // mode toggle
                g_degMode = !g_degMode;
                break;
            case 6: // change sign – wrap in -(...)
                if (g_expr.length() > 0) g_expr = "-(" + g_expr + ")";
                g_result = "";
                break;
            case 7: // ANS
                g_expr += String(g_ans, 8);
                g_result = "";
                break;
        }
        drawCalcScreen();
    }
}

#endif // ARDUINO
