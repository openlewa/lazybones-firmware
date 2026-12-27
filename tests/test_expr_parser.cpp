/*
 * Host-side unit tests for the expression parser.
 * Build:  cd tests && make
 * Run:    ./test_expr_parser
 *
 * Does NOT require Arduino or ESP-IDF; uses only the C++ standard library.
 */
#include "../src/modules/calculator/expr_parser.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>

static int passed = 0;
static int failed = 0;

static void check(const char *expr, double expected, double tol = 1e-9,
                  bool useRad = true, const char *msg = nullptr) {
    ExprParser p;
    p.setAngleMode(useRad ? ExprParser::RAD : ExprParser::DEG);
    double result;
    std::string err;
    bool ok = p.evaluate(expr, result, err);
    if (!ok) {
        printf("FAIL  %-40s  error: %s\n", expr, err.c_str());
        failed++;
        return;
    }
    double diff = std::fabs(result - expected);
    if (diff > tol && !(std::isnan(expected) && std::isnan(result))) {
        printf("FAIL  %-40s  got %.10g  expected %.10g  diff %.2e\n",
               expr, result, expected, diff);
        failed++;
    } else {
        printf("PASS  %-40s  = %.10g\n", expr, result);
        passed++;
    }
    (void)msg;
}

static void check_error(const char *expr) {
    ExprParser p;
    double result;
    std::string err;
    bool ok = p.evaluate(expr, result, err);
    if (!ok) {
        printf("PASS  error expected for %-30s  err: %s\n", expr, err.c_str());
        passed++;
    } else {
        printf("FAIL  expected error for %-30s  but got %.10g\n", expr, result);
        failed++;
    }
}

int main() {
    printf("=== Expression Parser Tests ===\n\n");

    // Basic arithmetic
    check("1+2",           3.0);
    check("10-3",          7.0);
    check("3*4",          12.0);
    check("15/3",          5.0);
    check("2^10",       1024.0);
    check("2^0.5",   std::sqrt(2.0));

    // Precedence
    check("2+3*4",        14.0);
    check("(2+3)*4",      20.0);
    check("2^3^2",    512.0);  // right-assoc: 2^(3^2) = 2^9 = 512

    // Unary minus
    check("-5",           -5.0);
    check("--5",           5.0);
    check("-(-3)",         3.0);
    check("2*-3",         -6.0);

    // Implicit multiplication
    check("2pi",    2.0 * M_PI);
    check("3e",     3.0 * M_E);
    check("2(3+4)", 14.0);

    // Constants
    check("pi",     M_PI);
    check("e",      M_E);
    check("tau",    2.0 * M_PI);
    check("phi",    1.6180339887498948482);

    // Trig (radians)
    check("sin(0)",       0.0);
    check("cos(0)",       1.0);
    check("sin(pi/2)",    1.0);
    check("cos(pi)",     -1.0);
    check("tan(pi/4)",    1.0, 1e-9);
    check("asin(1)",      M_PI / 2.0);
    check("acos(1)",      0.0);
    check("atan(1)",      M_PI / 4.0);

    // Trig (degrees)
    check("sin(90)",      1.0,  1e-9, false);
    check("cos(0)",       1.0,  1e-9, false);
    check("tan(45)",      1.0,  1e-9, false);
    check("asin(1)",      90.0, 1e-9, false);
    check("acos(0)",      90.0, 1e-9, false);
    check("atan(1)",      45.0, 1e-9, false);

    // Logs and exponents
    check("log(1)",       0.0);
    check("ln(1)",        0.0);
    check("log(e)",       1.0);
    check("log2(8)",      3.0);
    check("log10(1000)", 3.0);
    check("exp(0)",       1.0);
    check("exp(1)",       M_E);

    // Roots
    check("sqrt(4)",       2.0);
    check("sqrt(2)",       std::sqrt(2.0));
    check("cbrt(27)",      3.0);
    check("cbrt(-8)",     -2.0);

    // Two-argument functions
    check("pow(2,10)",  1024.0);
    check("atan2(1,1)", M_PI / 4.0);
    check("max(3,7)",    7.0);
    check("min(3,7)",    3.0);
    check("mod(10,3)",   1.0);
    check("hypot(3,4)",  5.0);

    // Other functions
    check("abs(-7)",     7.0);
    check("floor(3.9)",  3.0);
    check("ceil(3.1)",   4.0);
    check("round(3.5)",  4.0);
    check("sign(-5)",   -1.0);
    check("sign(0)",     0.0);
    check("sign(3)",     1.0);

    // Variables
    {
        ExprParser p;
        p.setVar("x", 3.0);
        double r; std::string e;
        bool ok = p.evaluate("x*x + 2*x + 1", r, e);
        bool pass = ok && std::fabs(r - 16.0) < 1e-9;
        printf("%s  %-40s  = %.10g\n", pass ? "PASS" : "FAIL",
               "x*x+2*x+1 (x=3)", r);
        if (pass) passed++; else failed++;
    }

    // evaluateAt
    {
        ExprParser p;
        double r; std::string e;
        bool ok = p.evaluateAt("x^2", 5.0, r, e);
        bool pass = ok && std::fabs(r - 25.0) < 1e-9;
        printf("%s  %-40s  = %.10g\n", pass ? "PASS" : "FAIL", "evaluateAt(x^2, 5)", r);
        if (pass) passed++; else failed++;
    }

    // ans variable
    {
        ExprParser p;
        p.setVar("ans", 10.0);
        double r; std::string e;
        bool ok = p.evaluate("ans + 5", r, e);
        bool pass = ok && std::fabs(r - 15.0) < 1e-9;
        printf("%s  %-40s  = %.10g\n", pass ? "PASS" : "FAIL", "ans+5 (ans=10)", r);
        if (pass) passed++; else failed++;
    }

    // Deg/rad conversion helpers
    check("deg(pi)",       180.0, 1e-9);
    check("rad(180)",      M_PI,  1e-9);

    // Whitespace handling
    check(" 1 + 2 ",       3.0);
    check("  sin ( 0 )",   0.0);

    // Error cases
    check_error("");
    check_error("1/0");     // division by zero
    check_error("foo(1)");  // unknown function
    check_error("xyz");     // unknown name
    check_error("(1+2");    // missing close paren

    printf("\n=== Results: %d passed, %d failed ===\n", passed, failed);
    return failed > 0 ? 1 : 0;
}
