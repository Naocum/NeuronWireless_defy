# Host unit tests for the uninterrupting macro player.
# Run from an MSYS2 UCRT64 shell: make -C tests/host
# -std=c++11 matches the firmware build flags.
CXX ?= g++
CXXFLAGS = -std=c++11 -Wall -Wextra -Werror -I../../src

test: test_unint_player.cpp ../../src/unint_player.cpp ../../src/unint_player.h
	$(CXX) $(CXXFLAGS) test_unint_player.cpp ../../src/unint_player.cpp -o test_unint_player
	./test_unint_player

.PHONY: test
