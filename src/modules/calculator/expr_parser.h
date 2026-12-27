#pragma once
#include <cmath>
#include <string>
#include <unordered_map>

/*
 * Recursive-descent expression parser.
 *
 * Supported:
 *   - Arithmetic: + - * / ^ (right-assoc)
 *   - Parentheses
 *   - Unary minus
 *   - Implicit multiplication: 2pi, 3sin(x), (2)(3)
 *   - Functions: sin cos tan asin acos atan sqrt cbrt log log2 log10 ln abs
 *                floor ceil round exp
 *   - Constants: pi e phi tau
 *   - Variable: x (set before evaluation)
 *   - Degree mode: sin_d cos_d tan_d, or set angle_mode=DEG and use sin/cos/tan
 *
 * Usage:
 *   ExprParser p;
 *   p.setVar("x", 3.14);
 *   p.setDegMode(false); // radians (default)
 *   double result;
 *   std::string err;
 *   if (!p.evaluate("sin(pi/2)", result, err)) Serial.println(err.c_str());
 */
class ExprParser {
public:
    enum AngleMode { RAD, DEG };

    ExprParser();

    void setVar(const std::string &name, double value);
    void setAngleMode(AngleMode m) { _angleMode = m; }
    AngleMode getAngleMode() const { return _angleMode; }

    // Returns true on success, false on error (error message written to errOut)
    bool evaluate(const std::string &expr, double &result, std::string &errOut);

    // Evaluate at a specific x value without permanently changing the variable
    bool evaluateAt(const std::string &expr, double x, double &result, std::string &errOut);

private:
    std::string _src;
    size_t _pos;
    std::unordered_map<std::string, double> _vars;
    AngleMode _angleMode;

    // --- lexer helpers ---
    void skipWs();
    bool atEnd() const { return _pos >= _src.size(); }
    char peek() const { return _pos < _src.size() ? _src[_pos] : '\0'; }
    char get() { return _pos < _src.size() ? _src[_pos++] : '\0'; }
    bool matchChar(char c) {
        if (peek() == c) { _pos++; return true; }
        return false;
    }

    // --- recursive descent ---
    double parseExpr(std::string &err);
    double parseAddSub(std::string &err);
    double parseMulDiv(std::string &err);
    double parsePow(std::string &err);
    double parseUnary(std::string &err);
    double parseAtom(std::string &err);
    double parseNumber(std::string &err);
    double parseFunc(const std::string &name, std::string &err);
    double applyTrig(const std::string &func, double arg);

    // convert arg to radians if in degree mode
    double toRad(double a) const { return (_angleMode == DEG) ? a * M_PI / 180.0 : a; }
    double fromRad(double a) const { return (_angleMode == DEG) ? a * 180.0 / M_PI : a; }
};
