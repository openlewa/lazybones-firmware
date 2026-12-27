CXX      ?= g++
CXXFLAGS  = -std=c++17 -O2 -Wall -Wextra -I../src -I../src/modules/calculator

# expr_parser.cpp is pure C++/standard-library; no Arduino headers needed.
SRCS = test_expr_parser.cpp ../src/modules/calculator/expr_parser.cpp
BIN  = test_expr_parser

all: $(BIN)

$(BIN): $(SRCS)
	$(CXX) $(CXXFLAGS) -o $@ $^ -lm

test: $(BIN)
	./$(BIN)

clean:
	rm -f $(BIN)

.PHONY: all test clean
