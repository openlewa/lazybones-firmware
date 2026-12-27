#include "expr_parser.h"
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <stdexcept>

ExprParser::ExprParser() : _pos(0), _angleMode(RAD) {
    _vars["pi"]  = M_PI;
    _vars["e"]   = M_E;
    _vars["phi"] = 1.6180339887498948482;
    _vars["tau"] = 2.0 * M_PI;
    _vars["inf"] = std::numeric_limits<double>::infinity();
}

void ExprParser::setVar(const std::string &name, double value) {
    _vars[name] = value;
}

bool ExprParser::evaluate(const std::string &expr, double &result, std::string &errOut) {
    _src = expr;
    _pos = 0;
    std::string err;
    result = parseExpr(err);
    if (!err.empty()) { errOut = err; return false; }
    skipWs();
    if (!atEnd()) {
        errOut = std::string("Unexpected char '") + peek() + "'";
        return false;
    }
    if (std::isnan(result) || std::isinf(result)) {
        // Allow it but flag it
        errOut.clear();
    }
    return true;
}

bool ExprParser::evaluateAt(const std::string &expr, double x, double &result, std::string &errOut) {
    double old = _vars.count("x") ? _vars.at("x") : std::numeric_limits<double>::quiet_NaN();
    _vars["x"] = x;
    bool ok = evaluate(expr, result, errOut);
    if (std::isnan(old)) _vars.erase("x");
    else _vars["x"] = old;
    return ok;
}

void ExprParser::skipWs() {
    while (_pos < _src.size() && std::isspace((unsigned char)_src[_pos])) _pos++;
}

// expr = addSub
double ExprParser::parseExpr(std::string &err) {
    if (!err.empty()) return 0;
    return parseAddSub(err);
}

// addSub = mulDiv (('+' | '-') mulDiv)*
double ExprParser::parseAddSub(std::string &err) {
    if (!err.empty()) return 0;
    double left = parseMulDiv(err);
    if (!err.empty()) return 0;
    while (true) {
        skipWs();
        if (peek() == '+') { _pos++; double r = parseMulDiv(err); if (!err.empty()) return 0; left += r; }
        else if (peek() == '-') { _pos++; double r = parseMulDiv(err); if (!err.empty()) return 0; left -= r; }
        else break;
    }
    return left;
}

// mulDiv = pow (('*' | '/' | implicit) pow)*
double ExprParser::parseMulDiv(std::string &err) {
    if (!err.empty()) return 0;
    double left = parsePow(err);
    if (!err.empty()) return 0;
    while (true) {
        skipWs();
        char c = peek();
        if (c == '*') {
            _pos++; double r = parsePow(err); if (!err.empty()) return 0; left *= r;
        } else if (c == '/') {
            _pos++; double r = parsePow(err); if (!err.empty()) return 0;
            if (r == 0.0) { err = "Division by zero"; return 0; }
            left /= r;
        } else {
            // Implicit multiplication: left side must have been a number/closing-paren,
            // right side must start with letter or '('
            if ((std::isalpha((unsigned char)c) || c == '(') && !atEnd()) {
                double r = parsePow(err); if (!err.empty()) return 0; left *= r;
            } else break;
        }
    }
    return left;
}

// pow = unary ('^' pow)?   -- right-associative
double ExprParser::parsePow(std::string &err) {
    if (!err.empty()) return 0;
    double base = parseUnary(err);
    if (!err.empty()) return 0;
    skipWs();
    if (peek() == '^') {
        _pos++;
        double exp = parsePow(err);
        if (!err.empty()) return 0;
        return std::pow(base, exp);
    }
    return base;
}

// unary = '-' unary | atom
double ExprParser::parseUnary(std::string &err) {
    if (!err.empty()) return 0;
    skipWs();
    if (peek() == '-') { _pos++; return -parseUnary(err); }
    if (peek() == '+') { _pos++; return parseUnary(err); }
    return parseAtom(err);
}

// atom = number | '(' expr ')' | func '(' expr ')' | constant/variable
double ExprParser::parseAtom(std::string &err) {
    if (!err.empty()) return 0;
    skipWs();
    if (atEnd()) { err = "Unexpected end of expression"; return 0; }

    char c = peek();

    // Parenthesized sub-expression
    if (c == '(') {
        _pos++;
        double v = parseExpr(err);
        if (!err.empty()) return 0;
        skipWs();
        if (!matchChar(')')) { err = "Expected ')'"; return 0; }
        return v;
    }

    // Number
    if (std::isdigit((unsigned char)c) || c == '.') {
        return parseNumber(err);
    }

    // Identifier: function name or constant/variable
    if (std::isalpha((unsigned char)c) || c == '_') {
        std::string name;
        while (_pos < _src.size() && (std::isalnum((unsigned char)_src[_pos]) || _src[_pos] == '_'))
            name += _src[_pos++];

        skipWs();

        // Is it a function call?
        if (peek() == '(') {
            return parseFunc(name, err);
        }

        // Built-in constants / variables
        if (_vars.count(name)) return _vars.at(name);

        err = std::string("Unknown name '") + name + "'";
        return 0;
    }

    err = std::string("Unexpected character '") + c + "'";
    return 0;
}

double ExprParser::parseNumber(std::string &err) {
    skipWs();
    size_t start = _pos;
    while (_pos < _src.size() && (std::isdigit((unsigned char)_src[_pos]) || _src[_pos] == '.'))
        _pos++;
    // Scientific notation: e.g. 1e-3, 1E+10
    // Only consume 'e'/'E' if it is immediately followed by a sign+digit or a digit,
    // so that "3e" (meaning 3 * e) is NOT swallowed into the number token.
    if (_pos < _src.size() && (_src[_pos] == 'e' || _src[_pos] == 'E')) {
        size_t e_pos = _pos;
        _pos++;
        bool has_sign = (_pos < _src.size() && (_src[_pos] == '+' || _src[_pos] == '-'));
        if (has_sign) _pos++;
        if (_pos < _src.size() && std::isdigit((unsigned char)_src[_pos])) {
            // Genuine scientific notation – consume exponent digits
            while (_pos < _src.size() && std::isdigit((unsigned char)_src[_pos])) _pos++;
        } else {
            // Not a valid exponent – roll back to before the 'e'/'E'
            _pos = e_pos;
        }
    }
    std::string tok = _src.substr(start, _pos - start);
    if (tok.empty()) { err = "Expected number"; return 0; }
    return std::stod(tok);
}

double ExprParser::parseFunc(const std::string &name, std::string &err) {
    // consume '('
    _pos++;
    double arg = parseExpr(err);
    if (!err.empty()) return 0;

    // Some functions take a second argument
    double arg2 = 0;
    bool hasArg2 = false;
    if (peek() == ',') {
        _pos++;
        arg2 = parseExpr(err);
        if (!err.empty()) return 0;
        hasArg2 = true;
    }

    skipWs();
    if (!matchChar(')')) { err = "Expected ')' after function arguments"; return 0; }

    // Single-argument functions
    if (name == "sin")   return std::sin(toRad(arg));
    if (name == "cos")   return std::cos(toRad(arg));
    if (name == "tan")   { double c = std::cos(toRad(arg)); if (c == 0) return std::numeric_limits<double>::infinity(); return std::sin(toRad(arg)) / c; }
    if (name == "asin")  return fromRad(std::asin(arg));
    if (name == "arcsin")return fromRad(std::asin(arg));
    if (name == "acos")  return fromRad(std::acos(arg));
    if (name == "arccos")return fromRad(std::acos(arg));
    if (name == "atan")  return fromRad(std::atan(arg));
    if (name == "arctan")return fromRad(std::atan(arg));
    if (name == "atan2" && hasArg2) return fromRad(std::atan2(arg, arg2));
    if (name == "sinh")  return std::sinh(arg);
    if (name == "cosh")  return std::cosh(arg);
    if (name == "tanh")  return std::tanh(arg);
    if (name == "sqrt")  return std::sqrt(arg);
    if (name == "cbrt")  return std::cbrt(arg);
    if (name == "abs")   return std::fabs(arg);
    if (name == "floor") return std::floor(arg);
    if (name == "ceil")  return std::ceil(arg);
    if (name == "round") return std::round(arg);
    if (name == "exp")   return std::exp(arg);
    if (name == "log" || name == "ln") return std::log(arg);
    if (name == "log2")  return std::log2(arg);
    if (name == "log10") return std::log10(arg);
    if (name == "pow" && hasArg2) return std::pow(arg, arg2);
    if (name == "pow" && !hasArg2) { err = "pow() needs two arguments"; return 0; }
    if (name == "deg")   return arg * 180.0 / M_PI;
    if (name == "rad")   return arg * M_PI / 180.0;
    if (name == "sign")  return (arg > 0) ? 1.0 : (arg < 0) ? -1.0 : 0.0;
    if (name == "max" && hasArg2) return std::fmax(arg, arg2);
    if (name == "min" && hasArg2) return std::fmin(arg, arg2);
    if (name == "mod" && hasArg2) return std::fmod(arg, arg2);
    if (name == "hypot" && hasArg2) return std::hypot(arg, arg2);

    err = std::string("Unknown function '") + name + "'";
    return 0;
}
